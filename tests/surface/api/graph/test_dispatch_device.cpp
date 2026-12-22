/**************************************************************************/
/* test_dispatch_device.cpp                                               */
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
 * @file test_dispatch_device.cpp
 * @brief Tests dispatch_device(): a raw command group reads the device it runs on while it is built.
 * @see tests/surface/api/graph/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/dispatch_device.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/runtime/advanced_controls.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>

#include "support/runtime_environment.hpp"

using namespace SushiRuntime;

namespace
{
    /** @brief Names one way a graph runs its command groups. */
    struct DispatchRow
    {
        const char* name;     /**< The row's name in the test's. */
        bool force_scheduler; /**< Whether the runtime keeps every run on the scheduler. */
        bool replay;          /**< Whether the graph allows a replay. */
    };

    /** @brief Fixture of the test that runs once per way a command group is built. */
    class Medium_DispatchDevice : public ::testing::TestWithParam<DispatchRow>
    {
    };
} // namespace

/** @brief Tests that a raw command group reads the device of the queue the runtime runs it on. */
TEST_P(Medium_DispatchDevice, ARawGroupReadsTheDeviceItRunsOn)
{
    Runtime& rt = TestSupport::RuntimeEnvironment::layer_runtime(GetParam().force_scheduler);
    Buffer<int> written = rt.buffer<int>(1).value();
    int* const word = written.data();
    std::optional<sycl::device> seen;
    Graph graph = rt.graph();
    graph.recorder().raw_kernel(Access(Reads{}, Writes(written)), [word, &seen](sycl::handler& h)
    {
        if (const sycl::device* device = dispatch_device())
            seen = *device;
        h.single_task([word] { *word = 1; });
    });
    graph.allow_replay(GetParam().replay);

    const auto ran = graph.run();

    ASSERT_TRUE(ran) << ran.error().message;
    ASSERT_TRUE(seen.has_value()) << "the command group found no device";
    EXPECT_EQ(*seen, rt.advanced().queue(DeviceIndex{0}).get_device());
    EXPECT_EQ(dispatch_device(), nullptr) << "no command group is being built";
}

INSTANTIATE_TEST_SUITE_P(Ways, Medium_DispatchDevice,
                         ::testing::Values(DispatchRow{"Scheduler", true, false},
                                           DispatchRow{"Chain", false, false},
                                           DispatchRow{"Replay", false, true}),
                         [](const ::testing::TestParamInfo<DispatchRow>& row)
                         {
                             return std::string(row.param.name);
                         });
