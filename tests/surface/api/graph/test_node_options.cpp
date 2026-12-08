/**************************************************************************/
/* test_node_options.cpp                                                  */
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
 * @file test_node_options.cpp
 * @brief Tests the widths, names and parameters a node takes from its options.
 * @see tests/surface/api/graph/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/device_sized.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/api/vocabulary/late_count.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/operation_kind.hpp>
#include <SushiRuntime/region/buffer_region.hpp>

#include "run_recorder.hpp"
#include "support/host_runtime.hpp"

using namespace SushiRuntime;

namespace
{
    /** @brief Checks that the observation holds one event per expected width, in recording order. */
    void expect_widths(const RunObservation& observation,
                       const std::vector<std::uint32_t>& expected)
    {
        ASSERT_EQ(observation.events.size(), expected.size());
        for (std::size_t i = 0; i < expected.size(); ++i)
        {
            EXPECT_EQ(observation.events[i].launched_width, expected[i]) << "node " << i;
            EXPECT_EQ(observation.events[i].live_width, expected[i]) << "node " << i;
        }
    }

    /** @brief Fixture of the node-option tests that need no device, which record graphs on a host runtime. */
    class Small_NodeOptionsWidth : public TestSupport::HostRuntimeTest
    {
    };

    /** @brief Fixture of the node-option test of the late-count and device-sized nodes, which run on a host runtime. */
    class Small_NodeOptionsLateWidth : public TestSupport::HostRuntimeTest
    {
    };
} // namespace

/** @brief Tests that each node of a rule reports the width it stated, not a buffer's size. */
TEST_F(Small_NodeOptionsWidth, EachNodeOfARuleReportsItsStatedWidth)
{
    constexpr std::size_t WIDE = 600;

    // The buffers are oversized by different amounts to expose a buffer width; see README.md.
    const Runtime& rt = runtime();
    auto values = rt.buffer<std::uint32_t>(WIDE + 9).value();
    auto copies = rt.buffer<std::uint32_t>(WIDE + 8).value();
    auto first  = rt.buffer<std::uint32_t>(1).value();
    for (std::size_t i = 0; i < WIDE; ++i)
        values[i] = static_cast<std::uint32_t>(i) + 1u;
    const std::uint32_t* v = values.data();
    std::uint32_t* c = copies.data();
    std::uint32_t* f = first.data();

    Testing::RunRecorder observed(rt);
    auto g = rt.graph();
    {
        Recorder& recorder = g.recorder();
        auto rule = recorder.rule();
        recorder.kernel(WIDE, Access(Reads(values), Writes(copies)),
                        [v, c](std::size_t i) { c[i] = v[i]; },
                        NodeOptions{WIDE});
        recorder.kernel(std::size_t{1}, Access(Reads(copies), Writes(first)),
                        [c, f](std::size_t) { f[0] = c[0]; },
                        NodeOptions{std::size_t{1}});
    }

    g.run().value();
    ASSERT_EQ(observed.count(), 1u);

    expect_widths(observed.last(), {static_cast<std::uint32_t>(WIDE), 1u});
    EXPECT_EQ(first[0], 1u);
}

/** @brief Tests that a resolver and a device-sized node report the widths they stated. */
TEST_F(Small_NodeOptionsLateWidth, ResolverAndDeviceSizedNodeReportTheirStatedWidths)
{
    constexpr std::size_t CAPACITY = 128;

    const Runtime& rt = runtime();
    auto out = rt.buffer<std::uint32_t>(CAPACITY + 8).value();
    for (std::size_t i = 0; i < CAPACITY + 8; ++i)
        out[i] = 0;
    std::uint32_t* o = out.data();

    const LateCount count = LateCount::fixed(CAPACITY);

    Testing::RunRecorder observed(rt);
    auto g = rt.graph();
    {
        Recorder& recorder = g.recorder();
        std::uint32_t* live =
            recorder.scratch<std::uint32_t>(1, out.device_index().value(), out.residency()).value();
        const BufferRegion live_region = recorder.borrowed_region(live, sizeof(std::uint32_t)).value();

        auto rule = recorder.rule();
        recorder.resolve(std::array<LateCount, 1>{count}, out.device_index().value(),
                         Access(Reads(), Writes(live_region)),
                         [live](const std::array<std::size_t, 1>& value)
                         {
                             live[0] = static_cast<std::uint32_t>(value[0]);
                         },
                         NodeOptions{std::size_t{1}});
        recorder.kernel(DeviceSized{CAPACITY, live, nullptr},
                        Access(Reads(live_region), Writes(out)),
                        [o](std::size_t t) { o[t] = 1u; },
                        NodeOptions{CAPACITY});
    }

    g.run().value();
    ASSERT_EQ(observed.count(), 1u);

    expect_widths(observed.last(), {1u, static_cast<std::uint32_t>(CAPACITY)});
    for (std::size_t t = 0; t < CAPACITY; ++t)
        EXPECT_EQ(out[t], 1u) << "item " << t;
    EXPECT_EQ(out[CAPACITY], 0u);
}

/** @brief Tests that an observed run reports the name and the operation a node stated. */
TEST_F(Small_NodeOptionsWidth, ANodeReportsTheNameAndTheOperationItStated)
{
    constexpr std::size_t WIDE = 64;

    const Runtime& rt = runtime();
    auto values = rt.buffer<std::uint32_t>(WIDE).value();
    for (std::size_t i = 0; i < WIDE; ++i)
        values[i] = static_cast<std::uint32_t>(i);
    std::uint32_t* v = values.data();

    Testing::RunRecorder observed(rt);
    auto g = rt.graph();
    {
        // The label and the parameters end with this scope, before the graph runs.
        const std::string label = "scale by three";
        const std::array<std::uint64_t, 2> parameters{3u, WIDE};
        g.recorder().kernel(WIDE, Access(Reads(values), Writes(values)),
                            [v](std::size_t i) { v[i] *= 3u; },
                            NodeOptions{WIDE, label, "options.scale"_op, {}, parameters});
    }

    g.run().value();
    ASSERT_EQ(observed.count(), 1u);
    const RunObservation observation = observed.last();

    ASSERT_NE(observation.table, nullptr);
    ASSERT_EQ(observation.table->size(), 1u);
    EXPECT_EQ(observation.table->rows()[0].name, "scale by three");
    EXPECT_TRUE(observation.table->rows()[0].operation == "options.scale"_op);
    expect_widths(observation, {static_cast<std::uint32_t>(WIDE)});
    EXPECT_EQ(values[WIDE - 1], static_cast<std::uint32_t>(WIDE - 1) * 3u);
}

/** @brief Tests that a node's own name is reported in place of the name of its rule. */
TEST_F(Small_NodeOptionsWidth, ANodeNameReplacesTheNameOfItsRule)
{
    constexpr std::size_t WIDE = 32;

    const Runtime& rt = runtime();
    auto first  = rt.buffer<std::uint32_t>(WIDE).value();
    auto second = rt.buffer<std::uint32_t>(WIDE).value();
    std::uint32_t* a = first.data();
    std::uint32_t* b = second.data();

    NodeOptions named;
    named.name = "own name";

    Testing::RunRecorder observed(rt);
    auto g = rt.graph();
    g.add(WIDE, Reads(), Writes(first), [a](std::size_t i) { a[i] = 1u; }, named)
        .name("rule name");
    g.add(WIDE, Reads(first), Writes(second), [a, b](std::size_t i) { b[i] = a[i]; })
        .name("rule name");

    g.run().value();
    ASSERT_EQ(observed.count(), 1u);
    const RunObservation observation = observed.last();

    ASSERT_NE(observation.table, nullptr);
    ASSERT_EQ(observation.table->size(), 2u);
    EXPECT_EQ(observation.table->rows()[0].name, "own name");
    EXPECT_FALSE(observation.table->rows()[0].operation.is_named());
    EXPECT_EQ(observation.table->rows()[1].name, "rule name");
}

/** @brief Tests that an add refused for its parameters records no node. */
TEST_F(Small_NodeOptionsWidth, ARefusedAddRecordsNoNode)
{
    constexpr std::size_t WIDE = 8;

    auto values = runtime().buffer<std::uint32_t>(WIDE).value();
    std::uint32_t* v = values.data();

    const std::array<std::uint64_t, 9> parameters{1u, 2u, 3u, 4u, 5u, 6u, 7u, 8u, 9u};
    NodeOptions options;
    options.parameters = parameters;

    auto g = runtime().graph();
    g.add(WIDE, Reads(), Writes(values), [v](std::size_t i) { v[i] = 0u; }, options);

    ASSERT_NE(g.refusal(), nullptr);
    EXPECT_EQ(g.refusal()->code, ErrorCode::InvalidGraph);
    EXPECT_EQ(g.size(), 0u);
}
