/**************************************************************************/
/* vector_add.hpp                                                         */
/**************************************************************************/
/*                          This file is part of:                         */
/*                              SushiRuntime                              */
/*              https://github.com/SushiSystems/SushiRuntime              */
/*                         https://sushisystems.io                        */
/**************************************************************************/
/* Copyright (c) 2026-present Mustafa Garip & Sushi Systems               */
/*                                                                        */
/* Licensed under the Apache License, Version 2.0 (the "License"); you    */
/* may not use this file except in compliance with the License. You may   */
/* obtain a copy of the License at                                        */
/*                                                                        */
/*     https://www.apache.org/licenses/LICENSE-2.0                        */
/*                                                                        */
/* Unless required by applicable law or agreed to in writing, software    */
/* distributed under the License is distributed on an "AS IS" BASIS,      */
/* WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or        */
/* implied. See the License for the specific language governing           */
/* permissions and limitations under the License.                         */
/**************************************************************************/

/**
 * @file vector_add.hpp
 * @brief Declares the vector-add operation the offload tests send, its kernel and its task.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <atomic>
#include <chrono>
#include <cstddef>
#include <memory>
#include <thread>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/cluster_load/offload_policy.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>

#include "usm_floats.hpp"

namespace DistributedTests
{
    using namespace SushiRuntime;
    using namespace SushiRuntime::Literals;
    using namespace SushiRuntime::Distributed;

    /** @brief Names the vector-add operation: out[i] = a[i] + b[i]. */
    inline constexpr auto K_VEC_ADD = "vec.add"_op;

    /** @brief Holds how long a test waits for a condition before it fails. */
    inline constexpr std::chrono::seconds K_WAIT{10};

    /** @brief Returns whether a condition became true within K_WAIT, yielding between checks. */
    template <typename Predicate>
    [[nodiscard]] bool eventually(Predicate is_met)
    {
        const auto deadline = std::chrono::steady_clock::now() + K_WAIT;
        while (!is_met())
        {
            if (std::chrono::steady_clock::now() >= deadline)
                return false;
            std::this_thread::yield();
        }
        return true;
    }

    /** @brief Returns the vector-add host kernel; it counts each run in @p runs. */
    inline KernelRegistry::HostKernel vec_add_kernel(std::atomic<int>& runs)
    {
        return [&runs](span<const BufferView> inputs, span<const BufferView> outputs,
                       const NodeOptions&)
        {
            const float* left = inputs[0].as<const float>();
            const float* right = inputs[1].as<const float>();
            float* sum = outputs[0].as<float>();
            const std::size_t count = outputs[0].size_bytes / sizeof(float);

            for (std::size_t index = 0; index < count; ++index)
                sum[index] = left[index] + right[index];
            runs.fetch_add(1, std::memory_order_relaxed);
        };
    }

    /**
     * @brief Returns a registry that holds the vector-add kernel.
     * @param runs Counts the kernel's runs; outlives the registry.
     */
    inline sushi_ptr<KernelRegistry> vec_add_kernels(std::atomic<int>& runs)
    {
        sushi_ptr<KernelRegistry> kernels = make_sushi<KernelRegistry>();
        kernels->register_host_kernel(K_VEC_ADD, vec_add_kernel(runs));
        return kernels;
    }

    /** @brief Returns options whose policy sends a task of any size to a worker. */
    inline ClusterOptions eager_options()
    {
        ClusterOptions options;
        options.policy = std::make_shared<LeastLoadedOffloadPolicy>(0);
        return options;
    }

    /** @brief Shares a buffer with the workers of a cluster. */
    inline void share(Cluster& cluster, const USMFloats& buffer)
    {
        cluster.share(buffer.handle(), buffer.size_bytes());
    }

    /**
     * @brief Adds an op-tagged task out = a + b whose local body computes the same sum.
     * @param options The node's options; the name and the operation are set here.
     */
    template <class Builder>
    void add_vec_add(Builder& graph, const char* name, const USMFloats& a, const USMFloats& b,
                     const USMFloats& out, NodeOptions options = NodeOptions())
    {
        options.name = name;
        options.operation = K_VEC_ADD;

        float* left = a.data();
        float* right = b.data();
        float* sum = out.data();
        const std::size_t count = out.count();
        Recorder& recorder = graph.recorder();
        const BufferRegion left_region =
            recorder.borrowed_region(left, a.count() * sizeof(float)).value();
        const BufferRegion right_region =
            recorder.borrowed_region(right, b.count() * sizeof(float)).value();
        const BufferRegion sum_region =
            recorder.borrowed_region(sum, count * sizeof(float)).value();
        graph.add_task(
            Reads(left_region, right_region), Writes(sum_region),
            [left, right, sum, count](sycl::queue& queue,
                                      const std::vector<sycl::event>&) -> sycl::event
            {
                return queue.submit([&](sycl::handler& handler)
                {
                    SushiRuntime::Detail::enqueue_host_task(handler, [=]
                    {
                        for (std::size_t index = 0; index < count; ++index)
                            sum[index] = left[index] + right[index];
                    });
                });
            }, options);
    }

    /**
     * @brief Adds a task with no operation that writes element i of a buffer as base + i, so
     *        no worker can run it.
     */
    inline void add_local_fill(Graph& graph, const char* name, const USMFloats& buffer, float base,
                               NodeOptions options = NodeOptions())
    {
        options.name = name;

        float* values = buffer.data();
        const std::size_t count = buffer.count();
        graph.add_task(
            Reads(),
            Writes(graph.recorder().borrowed_region(values, count * sizeof(float)).value()),
            [values, count, base](sycl::queue& queue,
                                  const std::vector<sycl::event>&) -> sycl::event
            {
                return queue.submit([&](sycl::handler& handler)
                {
                    SushiRuntime::Detail::enqueue_host_task(handler, [=]
                    {
                        for (std::size_t index = 0; index < count; ++index)
                            values[index] = base + static_cast<float>(index);
                    });
                });
            }, options);
    }
} // namespace DistributedTests
