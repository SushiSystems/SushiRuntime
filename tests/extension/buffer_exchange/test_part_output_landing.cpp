/**************************************************************************/
/* test_part_output_landing.cpp                                           */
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
 * @file test_part_output_landing.cpp
 * @brief Tests PartOutputLanding on its own: the device of its inputs and a finish before its runs arrived.
 * @see modules/extension/buffer_exchange/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/buffer_exchange/part_output_landing.hpp>

#include "support/made_up_handle.hpp"
#include "support/shared_buffer_rig.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Names the task every landing in this file serves. */
    constexpr std::uint64_t K_TASK = 7;

    /** @brief Names the device the part reads and writes. */
    constexpr std::size_t K_DEVICE = 1;

    /** @brief Tests that the landing serves only its own input version from its device. */
    TEST(Small_PartOutputLanding, ItNamesItsDeviceForItsInputVersionAlone)
    {
        BufferHandle input;
        input.id = TestSupport::made_up_handle(0x10);
        input.version = 3;
        input.size_bytes = 16;
        const PartOutputLanding landing(K_TASK, K_DEVICE, span<const BufferHandle>(&input, 1),
                                        span<const BufferHandle>{}, span<const ByteRuns>{});

        EXPECT_EQ(landing.input_device(input.id, 3), std::optional<std::size_t>(K_DEVICE));
        EXPECT_EQ(landing.input_device(input.id, 4), std::nullopt);
        EXPECT_EQ(landing.input_device(TestSupport::made_up_handle(0x20), 3), std::nullopt);
    }

    /** @brief Tests that a part whose one run never arrived does not finish whole. */
    TEST(Small_PartOutputLanding, APartWithARunMissingDoesNotFinishWhole)
    {
        TestSupport::SharedBufferRig rig;
        std::mutex mutex;
        std::atomic<std::uint64_t> received{0};
        std::atomic<std::uint64_t> stale{0};
        LandingContext context{rig.buffers(), mutex, received, stale};

        BufferHandle output;
        output.id = TestSupport::made_up_handle(0x30);
        output.version = 1;
        output.size_bytes = 64;
        ByteRuns runs;
        runs.start = 0;
        runs.run_length = 32;
        runs.run_stride = 32;
        runs.run_count = 1;
        PartOutputLanding landing(K_TASK, K_DEVICE, span<const BufferHandle>{}, span<const BufferHandle>(&output, 1),
                                  span<const ByteRuns>(&runs, 1));

        EXPECT_FALSE(landing.finish(context, K_TASK, span<const BufferHandle>(&output, 1)));
        EXPECT_EQ(received.load(), 0u);
    }
} // namespace
