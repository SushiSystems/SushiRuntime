/**************************************************************************/
/* test_node_split.cpp                                                    */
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
 * @file test_node_split.cpp
 * @brief Tests NodeSplit, how a node states as data that it may run in parts.
 * @see tests/foundation/machine/README.md
 * @author Mustafa Garip
 */

#include <functional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/machine/node_split.hpp>

using namespace SushiRuntime;

namespace
{
    /** @brief Returns a split with every field set. */
    NodeSplit full_split()
    {
        NodeSplit split;
        split.axis = 1;
        split.extent = 64;
        split.reads = {OperandMap{0, RangeMap{WholeMap{256}}}};
        split.writes = {OperandMap{1, RangeMap{BandMap{0, 4}}}};
        split.operation = "split.test"_op;
        split.parameters = {3, 5};
        split.grain = 8;
        split.cost = PartCost{CostTerm{0, 2, 0}, CostTerm{0, 8, 0}};
        split.join = SplitJoin{JoinKind::Fold, "split.fold"_op};
        return split;
    }

    /** @brief Names one field of a split and a change to it. */
    struct FieldRow
    {
        const char* field;                      /**< The field the change touches. */
        std::function<void(NodeSplit&)> change; /**< Changes that field alone. */
    };

    /** @brief Returns one row per field of NodeSplit. */
    std::vector<FieldRow> field_rows()
    {
        return {
            {"axis", [](NodeSplit& s) { s.axis = 2; }},
            {"extent", [](NodeSplit& s) { s.extent = 65; }},
            {"reads", [](NodeSplit& s) { s.reads[0].map = RangeMap{WholeMap{128}}; }},
            {"writes", [](NodeSplit& s) { s.writes[0].operand = 2; }},
            {"operation", [](NodeSplit& s) { s.operation = "split.other"_op; }},
            {"parameters", [](NodeSplit& s) { s.parameters[1] = 6; }},
            {"grain", [](NodeSplit& s) { s.grain = 4; }},
            {"cost", [](NodeSplit& s) { s.cost.bytes.linear = 9; }},
            {"join kind", [](NodeSplit& s) { s.join.kind = JoinKind::None; }},
            {"join fold", [](NodeSplit& s) { s.join.fold = "split.other"_op; }},
        };
    }
} // namespace

/** @brief Tests that a default split names axis zero, no extent, no operand, no operation, grain 1 and no join. */
TEST(Small_NodeSplit, ADefaultSplitStatesNothingButAGrainOfOne)
{
    const NodeSplit split;

    EXPECT_EQ(split.axis, 0u);
    EXPECT_EQ(split.extent, 0u);
    EXPECT_TRUE(split.reads.empty());
    EXPECT_TRUE(split.writes.empty());
    EXPECT_FALSE(split.operation.is_named());
    EXPECT_TRUE(split.parameters.empty());
    EXPECT_EQ(split.grain, 1u);
    EXPECT_FALSE(split.cost.is_stated());
    EXPECT_EQ(split.join.kind, JoinKind::None);
}

/** @brief Tests that two splits built alike compare equal. */
TEST(Small_NodeSplit, TwoEqualSplitsCompareEqual)
{
    EXPECT_EQ(full_split(), full_split());
}

/** @brief Tests that a split that differs in any one field compares unequal. */
TEST(Small_NodeSplit, ASplitThatDiffersInAnyOneFieldIsNotEqual)
{
    for (const FieldRow& row : field_rows())
    {
        NodeSplit changed = full_split();
        row.change(changed);
        EXPECT_NE(changed, full_split()) << row.field;
    }
}
