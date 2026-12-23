/**************************************************************************/
/* increment_kernel.hpp                                                   */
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
 * @file increment_kernel.hpp
 * @brief Declares the operation the master of the benchmark sends out and the worker's kernel.
 * @author Mustafa Garip
 * @see applications/benchmarks/cluster_transfer/README.md
 */

#pragma once

#include <cstddef>

#include <sycl/sycl.hpp>

#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>

/** @brief Holds the benchmark of the transfers between a master and one worker. */
namespace ClusterTransfer
{
    using SushiRuntime::operator""_op;

    /** @brief Names the operation that writes each element of its input plus one. */
    inline constexpr auto K_INCREMENT = "benchmark.cluster_transfer.increment"_op;

    /** @brief Writes one element of the output. */
    inline void increment_element(const float* input, float* output, std::size_t index) noexcept
    {
        output[index] = input[index] + 1.0f;
    }

    /** @brief Runs K_INCREMENT on the machine that received the task. */
    inline sycl::event
    increment(sycl::queue& queue, SushiRuntime::span<const SushiRuntime::Distributed::BufferView> inputs,
              SushiRuntime::span<const SushiRuntime::Distributed::BufferView> outputs,
              const SushiRuntime::NodeOptions&)
    {
        const float* input = inputs[0].as<const float>();
        float* output = outputs[0].as<float>();
        const std::size_t count = outputs[0].size_bytes / sizeof(float);

        return queue.parallel_for(sycl::range<1>(count), [input, output](sycl::id<1> id)
        {
            increment_element(input, output, id[0]);
        });
    }

    /** @brief Registers the worker's kernel. */
    inline void register_kernels(SushiRuntime::Distributed::KernelRegistry& kernels)
    {
        kernels.register_kernel(K_INCREMENT, increment);
    }
} // namespace ClusterTransfer
