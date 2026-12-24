/**************************************************************************/
/* test_registered_task.cpp                                               */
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
 * @file test_registered_task.cpp
 * @brief Tests record_registered_task(): the recorded node runs the registered kernel on this machine.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <atomic>
#include <chrono>
#include <cstddef>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/registered_task.hpp>
#include <SushiRuntime/machine/pin_policy.hpp>

#include "support/eventually.hpp"
#include "support/runtime_environment.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /// @brief Names the operation of the host kernels below.
    const OperationID K_HOST_KERNEL(78);

    /** @brief Records one task of K_HOST_KERNEL that writes @p out and reads nothing. */
    void record_host_task(Graph& graph, const KernelRegistry& kernels, Buffer<int>& out)
    {
        NodeOptions options;
        options.operation = K_HOST_KERNEL;
        const TaskBuffer outputs[1] = {
            {BufferView{out.data(), out.size() * sizeof(int)}, out.handle()}};
        graph.extend([&](Recorder& recorder)
        {
            record_registered_task(recorder, kernels, options, span<const TaskBuffer>(),
                                   span<const TaskBuffer>(outputs, 1));
        });
    }
} // namespace

/**
 * @brief Runs the registered-task tests on the program's one runtime.
 */
class Medium_RegisteredTask : public TestSupport::RuntimeTest
{
};

/** @brief Tests that a run with no cluster calls the registered kernel with the task's views. */
TEST_F(Medium_RegisteredTask, TheKernelRunsLocally)
{
    constexpr std::size_t K_COUNT = 8;
    Runtime& runtime = RuntimeTest::runtime();
    auto in = runtime.buffer<float>(K_COUNT).value();
    auto out = runtime.buffer<float>(K_COUNT).value();
    for (std::size_t index = 0; index < K_COUNT; ++index)
    {
        in.data()[index] = static_cast<float>(index);
        out.data()[index] = -1.0f;
    }

    const OperationID op(77);
    sushi_ptr<KernelRegistry> kernels = make_sushi<KernelRegistry>();
    kernels->register_kernel(op, [](sycl::queue& queue, span<const BufferView> inputs,
                                    span<const BufferView> outputs, const NodeOptions&)
    {
        const float* source = inputs[0].as<const float>();
        float* target = outputs[0].as<float>();
        const std::size_t count = outputs[0].size_bytes / sizeof(float);
        return queue.parallel_for(sycl::range<1>(count), [=](sycl::id<1> index)
        {
            target[index[0]] = source[index[0]] * 2.0f;
        });
    });

    NodeOptions options;
    options.operation = op;
    const TaskBuffer inputs[1] = {{BufferView{in.data(), K_COUNT * sizeof(float)}, in.handle()}};
    const TaskBuffer outputs[1] = {{BufferView{out.data(), K_COUNT * sizeof(float)}, out.handle()}};
    auto graph = runtime.graph();
    graph.extend([&](Recorder& recorder)
    {
        record_registered_task(recorder, *kernels, options, span<const TaskBuffer>(inputs, 1),
                               span<const TaskBuffer>(outputs, 1));
    });
    graph.run().value();
    for (std::size_t index = 0; index < K_COUNT; ++index)
        EXPECT_EQ(out.data()[index], 2.0f * static_cast<float>(index)) << "at " << index;
}

/** @brief Tests that two host kernels run at once on a runtime whose device work leaves from one thread. */
TEST(Medium_RegisteredHostKernel, Regression_TwoThatStayHereRunAtOnceWithTheSubmitFunnelOn)
{
    RuntimeConfig config;
    config.worker_count = 2;
    config.pinning = PinPolicy::Float;
    config.submit_funnel = true;
    Runtime runtime = Runtime::create(config).value();

    std::atomic<int> started{0};
    sushi_ptr<KernelRegistry> kernels = make_sushi<KernelRegistry>();
    kernels->register_host_kernel(
        K_HOST_KERNEL,
        [&started](span<const BufferView>, span<const BufferView> outputs, const NodeOptions&)
        {
            started.fetch_add(1);
            const bool met = TestSupport::eventually([&started] { return started.load() == 2; },
                                                     std::chrono::seconds(2));
            *outputs[0].as<int>() = met ? 1 : 0;
        });

    Buffer<int> first = runtime.buffer<int>(1, DeviceIndex{0}, Residency::Host).value();
    Buffer<int> second = runtime.buffer<int>(1, DeviceIndex{0}, Residency::Host).value();
    Graph graph = runtime.graph();
    record_host_task(graph, *kernels, first);
    record_host_task(graph, *kernels, second);
    graph.run().value();

    EXPECT_EQ(*first.data(), 1);
    EXPECT_EQ(*second.data(), 1);
}

/** @brief Tests that a runtime without a device runs a registered host kernel. */
TEST(Small_RegisteredHostKernel, Regression_ItRunsOnARuntimeWithoutADevice)
{
    Runtime runtime = Runtime::create_host().value();
    sushi_ptr<KernelRegistry> kernels = make_sushi<KernelRegistry>();
    kernels->register_host_kernel(
        K_HOST_KERNEL,
        [](span<const BufferView>, span<const BufferView> outputs, const NodeOptions&)
        {
            *outputs[0].as<int>() = 7;
        });

    Buffer<int> out = runtime.buffer<int>(1).value();
    *out.data() = 0;
    Graph graph = runtime.graph();
    record_host_task(graph, *kernels, out);
    graph.run().value();

    EXPECT_EQ(*out.data(), 7);
}
