/**************************************************************************/
/* test_sink_part_end.cpp                                                 */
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
 * @file test_sink_part_end.cpp
 * @brief Tests SinkPartEnd: each call reaches the PartSink bound last.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <cstddef>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/part_sink.hpp>
#include <SushiRuntime/offload_coordination/sink_part_end.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    using Internal::Graph::Node;

    /** @brief Records the node of each completed part, each part handed back and each error. */
    class RecordingPartSink final : public Internal::Graph::PartSink
    {
        public:
            void complete_part(Node& node) override
            {
                completed.push_back(&node);
            }

            void rerun_part(Node&, std::size_t part) override
            {
                reruns.push_back(part);
            }

            void fail_part(Node&, Error error) override
            {
                failures.push_back(std::move(error.message));
            }

            std::vector<Node*> completed;      /**< Nodes whose part ended whole. */
            std::vector<std::size_t> reruns;   /**< Parts handed back, by index. */
            std::vector<std::string> failures; /**< The message each failed part ended with. */
    };

    /** @brief Tests that each end of a part reaches the sink bound last and no other. */
    TEST(Small_SinkPartEnd, EachCallReachesTheSinkBoundLast)
    {
        RecordingPartSink first;
        RecordingPartSink second;
        SinkPartEnd end;
        EXPECT_EQ(end.sink(), nullptr);

        end.bind(first);
        end.bind(second);
        sushi_ptr<Node> node = make_sushi<Node>();
        PartEnd& port = end;
        port.complete(*node);
        port.rerun(*node, 3);
        port.fail(*node, Error{ErrorCode::DeviceLost, "torn"});

        EXPECT_EQ(end.sink(), &second);
        EXPECT_TRUE(first.completed.empty());
        EXPECT_TRUE(first.reruns.empty());
        EXPECT_TRUE(first.failures.empty());
        ASSERT_EQ(second.completed.size(), 1u);
        EXPECT_EQ(second.completed[0], node.get());
        EXPECT_EQ(second.reruns, std::vector<std::size_t>{3});
        EXPECT_EQ(second.failures, std::vector<std::string>{"torn"});
    }
} // namespace
