/**************************************************************************/
/* test_node_stamp.cpp                                                    */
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
 * @file test_node_stamp.cpp
 * @brief Tests that a node accepts parameters up to the limit and refuses one past it.
 * @see tests/surface/api/detail/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/api/detail/node_stamp.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/machine/node_split.hpp>

#include "support/host_runtime.hpp"

using namespace SushiRuntime;

namespace
{
    /** @brief Elements the node of every row launches over. */
    constexpr std::size_t K_WIDTH = 8;

    /** @brief Names a row: how many parameters the node states and what the graph does with it. */
    struct ParameterRow
    {
        const char* name;            /**< The row's name in a report. */
        std::size_t count;           /**< Parameters stated in the options. */
        bool refused;                /**< Whether the graph refuses the add. */
        std::size_t recorded_nodes;  /**< Nodes the graph holds afterwards. */
    };

    /** @brief Returns the name a row carries in a report. */
    std::string row_name(const ::testing::TestParamInfo<ParameterRow>& info)
    {
        return info.param.name;
    }
} // namespace

/** @brief Fixture of the rows that add a node stating parameters to a graph of a host runtime. */
class Small_NodeParameterLimit : public TestSupport::HostRuntimeTest,
                                  public ::testing::WithParamInterface<ParameterRow>
{
};

/** @brief Tests that parameters up to the limit are accepted and one past it is refused. */
TEST_P(Small_NodeParameterLimit, ParametersUpToTheLimitAreAcceptedAndOnePastIsRefused)
{
    const Runtime& rt = runtime();
    auto values = rt.buffer<std::uint32_t>(K_WIDTH).value();
    std::uint32_t* words = values.data();
    const std::array<std::uint64_t, NodeOptions::K_MAX_PARAMETERS + 1> parameters{};
    NodeOptions options;
    options.parameters = span<const std::uint64_t>(parameters.data(), GetParam().count);
    auto graph = rt.graph();

    graph.add(K_WIDTH, Reads(), Writes(values), [words](std::size_t i) { words[i] = 0u; }, options);

    EXPECT_EQ(graph.refusal() != nullptr, GetParam().refused);
    EXPECT_EQ(graph.size(), GetParam().recorded_nodes);
}

INSTANTIATE_TEST_SUITE_P(
    Rows, Small_NodeParameterLimit,
    ::testing::Values(ParameterRow{"AtTheLimit", NodeOptions::K_MAX_PARAMETERS, false, 1},
                      ParameterRow{"OnePastTheLimit", NodeOptions::K_MAX_PARAMETERS + 1, true, 0}),
    row_name);

namespace
{
    /** @brief Returns a split that keeps every rule: a named operation, one written operand, grain 1. */
    NodeSplit admitted_split()
    {
        NodeSplit split;
        split.extent = 8;
        split.operation = "stamp.part"_op;
        split.writes = {OperandMap{0, RangeMap{BandMap{0, 4}}}};
        return split;
    }

    /** @brief Names one rule of a split and the change that breaks it. */
    struct SplitRuleRow
    {
        const char* rule;                       /**< The rule the change breaks. */
        std::function<void(NodeSplit&)> breaks; /**< Breaks that rule alone. */
    };

    /** @brief Returns one row per rule split_refusal() holds a split to. */
    std::vector<SplitRuleRow> split_rule_rows()
    {
        return {
            {"no operation", [](NodeSplit& s) { s.operation = OperationID{}; }},
            {"no written operand", [](NodeSplit& s) { s.writes.clear(); }},
            {"grain zero", [](NodeSplit& s) { s.grain = 0; }},
            {"fold with no operation", [](NodeSplit& s) { s.join = SplitJoin{JoinKind::Fold, OperationID{}}; }},
            {"too many parameters",
             [](NodeSplit& s) { s.parameters.assign(K_MAX_SPLIT_PARAMETERS + 1, 0); }},
        };
    }
} // namespace

/** @brief Tests that a split breaking any one rule is refused with InvalidArgument. */
TEST(Small_NodeSplitRefusal, ASplitBreakingAnyOneRuleIsRefused)
{
    for (const SplitRuleRow& row : split_rule_rows())
    {
        auto split = std::make_shared<NodeSplit>(admitted_split());
        row.breaks(*split);
        NodeOptions options;
        options.split = split;

        const std::optional<Error> refused = Detail::split_refusal(options, 0);

        ASSERT_TRUE(refused.has_value()) << row.rule;
        EXPECT_EQ(refused->code, ErrorCode::InvalidArgument) << row.rule;
    }
}

/** @brief Tests that a split whose bytes or cost pass 2^64 over its extent is refused. */
TEST(Small_NodeSplitRefusal, ASplitWhoseBytesOrCostOverflowIsRefused)
{
    const std::vector<SplitRuleRow> rows = {
        {"written band past 2^64", [](NodeSplit& s) { s.writes = {OperandMap{0, RangeMap{BandMap{0, 1ull << 62}}}}; }},
        {"read panel past 2^64",
         [](NodeSplit& s) { s.reads = {OperandMap{1, RangeMap{PanelMap{0, 4, 1ull << 62, 8}}}}; }},
        {"linear cost past 2^64", [](NodeSplit& s) { s.cost.operations = CostTerm{0, 1ull << 62, 0}; }},
        {"slope cost past 2^64", [](NodeSplit& s) { s.cost.bytes = CostTerm{0, 0, 1ull << 60}; }},
    };
    for (const SplitRuleRow& row : rows)
    {
        auto split = std::make_shared<NodeSplit>(admitted_split());
        row.breaks(*split);
        NodeOptions options;
        options.split = split;

        const std::optional<Error> refused = Detail::split_refusal(options, 0);

        ASSERT_TRUE(refused.has_value()) << row.rule;
        EXPECT_EQ(refused->code, ErrorCode::InvalidArgument) << row.rule;
    }
}

/** @brief Tests that a split keeping every rule is admitted. */
TEST(Small_NodeSplitRefusal, ASplitKeepingEveryRuleIsAdmitted)
{
    NodeOptions options;
    options.split = std::make_shared<NodeSplit>(admitted_split());

    EXPECT_FALSE(Detail::split_refusal(options, 0).has_value());
}

/** @brief Tests that a split carrying K_MAX_SPLIT_PARAMETERS words, past a node's own cap, is admitted. */
TEST(Small_NodeSplitRefusal, ASplitAtTheSplitParameterCapIsAdmitted)
{
    NodeSplit split = admitted_split();
    split.parameters.assign(K_MAX_SPLIT_PARAMETERS, 0);
    NodeOptions options;
    options.split = std::make_shared<NodeSplit>(split);

    EXPECT_FALSE(Detail::split_refusal(options, 0).has_value());
}

/** @brief Tests that a stamp holds the parameters of the options, in order, and how many there were. */
TEST(Small_NodeStamp, TheStampHoldsTheParametersOfTheOptionsInOrder)
{
    const std::array<std::uint64_t, 3> given{7, 9, 11};
    NodeOptions options;
    options.parameters = span<const std::uint64_t>(given.data(), given.size());

    const Detail::NodeStamp stamp(options, nullptr);

    EXPECT_EQ(stamp.parameter_count, 3u);
    EXPECT_EQ(stamp.parameters[0], 7u);
    EXPECT_EQ(stamp.parameters[1], 9u);
    EXPECT_EQ(stamp.parameters[2], 11u);
    EXPECT_EQ(stamp.parameters[3], 0u);
}

/** @brief Tests that a stamp holds the promise of the options, and none when the options made none. */
TEST(Small_NodeStamp, TheStampHoldsThePromiseToOrderAfterDependencies)
{
    NodeOptions promised;
    promised.orders_after_dependencies = true;

    EXPECT_TRUE(Detail::NodeStamp(promised, nullptr).orders_after_dependencies);
    EXPECT_FALSE(Detail::NodeStamp(NodeOptions{}, nullptr).orders_after_dependencies);
}

/**
 * @brief Tests that a stamp holds the promise to submit fixed work, and none when the options made
 *        none.
 */
TEST(Small_NodeStamp, TheStampHoldsThePromiseToSubmitFixedWork)
{
    NodeOptions promised;
    promised.submits_fixed_work = true;

    EXPECT_TRUE(Detail::NodeStamp(promised, nullptr).submits_fixed_work);
    EXPECT_FALSE(Detail::NodeStamp(NodeOptions{}, nullptr).submits_fixed_work);
}

/** @brief Tests that the stamp holds a copy, so a source that changes after stamping does not reach it. */
TEST(Small_NodeStamp, TheStampHoldsACopyAndNotTheCallersStorage)
{
    std::array<std::uint64_t, 2> given{3, 4};
    NodeOptions options;
    options.parameters = span<const std::uint64_t>(given.data(), given.size());

    const Detail::NodeStamp stamp(options, nullptr);
    given = {100, 200};

    EXPECT_EQ(stamp.parameters[0], 3u);
    EXPECT_EQ(stamp.parameters[1], 4u);
}

/** @brief Tests that parameters up to the limit all reach the stamp. */
TEST(Small_NodeStamp, ParametersUpToTheLimitAllReachTheStamp)
{
    std::array<std::uint64_t, NodeOptions::K_MAX_PARAMETERS> given{};
    for (std::size_t i = 0; i < given.size(); ++i)
        given[i] = 1000 + i;
    NodeOptions options;
    options.parameters = span<const std::uint64_t>(given.data(), given.size());

    const Detail::NodeStamp stamp(options, nullptr);

    EXPECT_EQ(stamp.parameter_count, NodeOptions::K_MAX_PARAMETERS);
    EXPECT_EQ(stamp.parameters, given);
}
