/**************************************************************************/
/* test_ledger_node_costs.cpp                                             */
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
 * @file test_ledger_node_costs.cpp
 * @brief Tests LedgerNodeCosts, node costs measured by a timed run of the plan.
 * @see tests/engine/execution/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/report/node_event_record.hpp>

#include <SushiRuntime/execution/ledger_node_costs.hpp>
#include <SushiRuntime/execution/stated_node_costs.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;

namespace
{
    /** @brief Returns a record of registration @p node that ran from @p start_ns to @p end_ns. */
    NodeEventRecord ran(std::uint32_t node, std::uint64_t start_ns, std::uint64_t end_ns)
    {
        NodeEventRecord record;
        record.node_index = node;
        record.start_ns = start_ns;
        record.end_ns = end_ns;
        return record;
    }
} // namespace

/** @brief Tests that a node costs the median of the times its records hold. */
TEST(Small_LedgerNodeCosts, ANodeCostsItsMedianRecordedTime)
{
    const StatedNodeCosts fallback({500.0});
    const std::vector<NodeEventRecord> records{ran(7, 0, 10), ran(7, 100, 130), ran(7, 200, 220)};

    const LedgerNodeCosts costs(records, {7}, fallback);

    EXPECT_DOUBLE_EQ(costs.node_ns(0), 20.0);
}

/** @brief Tests that a node the run left no record for costs what the fallback gives. */
TEST(Small_LedgerNodeCosts, ANodeWithNoRecordCostsTheFallback)
{
    const StatedNodeCosts fallback({500.0, 700.0});
    const std::vector<NodeEventRecord> records{ran(3, 0, 10)};

    const LedgerNodeCosts costs(records, {3, 4}, fallback);

    EXPECT_DOUBLE_EQ(costs.node_ns(1), 700.0);
}
