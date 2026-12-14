/**************************************************************************/
/* test_batch_run_handle.cpp                                              */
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
 * @file test_batch_run_handle.cpp
 * @brief Tests BatchRunHandle: the handle of an empty batch and a second wait.
 * @see tests/surface/api/graph/README.md
 * @author Mustafa Garip
 */

#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/graph/batch_run_handle.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/run_batch.hpp>
#include <SushiRuntime/core/error.hpp>

#include "support/host_runtime.hpp"

using namespace SushiRuntime;

/** @brief Fixture of the batch handle tests, which run on a host runtime and step its executor. */
class Small_BatchRunHandle : public TestSupport::HostRuntimeTest
{
};

/** @brief Tests that an empty batch starts nothing and its wait succeeds. */
TEST_F(Small_BatchRunHandle, AnEmptyBatchIsASuccessfulNoOp)
{
    auto handle = RunBatch().run_async().value();
    const bool pending = handle.pending();
    const auto report = handle.wait();

    EXPECT_FALSE(pending);
    ASSERT_TRUE(report.has_value());
    EXPECT_TRUE(report->is_successful);
}

/** @brief Tests that a second wait on one handle is refused with InvalidState. */
TEST_F(Small_BatchRunHandle, ASecondWaitIsRefusedAsInvalidState)
{
    std::vector<int> order;
    Graph graph = runtime().graph();
    graph.add_host([&order]() { order.push_back(1); });
    auto handle = RunBatch().add(graph).run_async().value();
    static_cast<void>(handle.wait());

    const auto again = handle.wait();

    ASSERT_FALSE(again.has_value());
    EXPECT_EQ(again.error().code, ErrorCode::InvalidState);
    EXPECT_EQ(order, (std::vector<int>{1}));
}
