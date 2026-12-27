/**************************************************************************/
/* test_runs_in_flight.cpp                                                */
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
 * @file test_runs_in_flight.cpp
 * @brief Tests RunsInFlight: which listed run a host access meets, once per call site.
 * @author Mustafa Garip
 * @see tests/engine/execution/README.md
 */

#include <future>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/cancel_signal.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/graph/task_graph.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/task_work.hpp>

#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/runs_in_flight.hpp>

#include "support/handle_table.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Execution;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    /** @brief An engine that runs nothing and says of its submitted run what the test sets. */
    class StatedEngine final : public ExecutionEngine
    {
        public:
            /** @brief Runs nothing. */
            Result<void> execute(CompiledGraph&) override { return {}; }

            /** @brief Submits nothing. */
            Result<void> submit(CompiledGraph&) override { return {}; }

            /** @brief Waits for nothing. */
            Result<void> complete() override { return {}; }

            /** @brief Returns what the test set. */
            bool run_finished() override { return finished; }

            /** @brief Stops nothing. */
            void shutdown() override
            {

            }

            /** @brief Returns a signal nobody raises. */
            const Detail::CancelSignal& cancel_signal() const noexcept override { return signal_; }

            /** @brief Whether the submitted run has ended. */
            bool finished = false;

        private:
            /** @brief The signal. */
            Detail::CancelSignal signal_;
    };

    /** @brief Says that every State is stepped by the plan. */
    bool steps_every_state(const void*, const void*)
    {
        return true;
    }
} // namespace

/** @brief Fixture of plan "plan", id 7, whose node "writer" writes one cell and reads another. */
class Small_RunsInFlight : public ::testing::Test
{
    protected:
        /** @brief Compiles the plan. */
        Small_RunsInFlight()
        {
            TaskGraph graph;
            const std::vector<BufferRegion> reads{TestSupport::region_at(&read_)};
            const std::vector<BufferRegion> writes{TestSupport::region_at(&written_)};
            Node& node = graph.add_node(TaskWork(), reads, writes);
            node.metadata.name = "writer";
            plan_ = graph.compile().value();
            plan_.label = "plan";
            plan_.graph_id = 7;
        }

        /** @brief Lists the plan as the submitted run. */
        void submit(const PlanInFlight& run)
        {
            runs_.reserve(1);
            runs_.add_submitted(run);
        }

        /** @brief Returns the writer an access to @p cell on @p line meets. */
        std::optional<WriterInFlight> conflict(const int& cell, int line,
                                               const void* state_view = nullptr)
        {
            return runs_.first_conflict(
                HostTouch{TestSupport::region_at(&cell).base, state_view, "caller.cpp", line},
                engine_);
        }

        int written_ = 0;    /**< The cell the node writes. */
        int read_ = 0;       /**< The cell the node reads. */
        CompiledGraph plan_; /**< The plan. */
        StatedEngine engine_; /**< The engine of the submitted run. */
        RunsInFlight runs_;  /**< The list under test. */
};

/** @brief Tests that a write of the submitted run is met and named. */
TEST_F(Small_RunsInFlight, AnAccessToAWrittenBufferMeetsTheNodeThatWritesIt)
{
    submit(PlanInFlight{&plan_});

    const std::optional<WriterInFlight> writer = conflict(written_, 1);

    ASSERT_TRUE(writer.has_value());
    EXPECT_EQ(writer->graph_label, "plan");
    EXPECT_EQ(writer->graph_id, 7u);
    EXPECT_EQ(writer->node, "writer");
}

/** @brief Tests that a buffer the plan only reads meets nothing. */
TEST_F(Small_RunsInFlight, AnAccessToAReadBufferMeetsNothing)
{
    submit(PlanInFlight{&plan_});

    EXPECT_FALSE(conflict(read_, 1).has_value());
}

/** @brief Tests that a call site is returned once per run while another line is returned too. */
TEST_F(Small_RunsInFlight, ACallSiteIsReturnedOncePerRun)
{
    submit(PlanInFlight{&plan_});

    EXPECT_TRUE(conflict(written_, 1).has_value());
    EXPECT_FALSE(conflict(written_, 1).has_value());
    EXPECT_TRUE(conflict(written_, 2).has_value());
    runs_.remove_submitted();
    EXPECT_FALSE(conflict(written_, 3).has_value());
    submit(PlanInFlight{&plan_});
    EXPECT_TRUE(conflict(written_, 1).has_value());
}

/** @brief Tests that a submitted run the engine finished meets nothing. */
TEST_F(Small_RunsInFlight, AFinishedRunMeetsNothing)
{
    submit(PlanInFlight{&plan_});
    engine_.finished = true;

    EXPECT_FALSE(conflict(written_, 1).has_value());
}

/** @brief Tests that a State the plan steps is met only by a run of more than one step. */
TEST_F(Small_RunsInFlight, ASteppedStateIsMetOnlyByARepeatingRun)
{
    const int view = 0;
    submit(PlanInFlight{&plan_, StateAdvances{nullptr, &steps_every_state}, false});
    EXPECT_FALSE(conflict(written_, 1, &view).has_value());
    runs_.remove_submitted();

    submit(PlanInFlight{&plan_, StateAdvances{nullptr, &steps_every_state}, true});
    EXPECT_TRUE(conflict(read_, 1, &view).has_value());
}

/** @brief Fixture of the test that needs a second thread. */
class Medium_RunsInFlight : public Small_RunsInFlight
{
};

/** @brief Tests that a driven run is met from another thread and not from its own. */
TEST_F(Medium_RunsInFlight, ADrivenRunIsMetOnlyFromAnotherThread)
{
    runs_.add_driven(PlanInFlight{&plan_});

    const auto met = [this]() { return conflict(written_, 1).has_value(); };
    EXPECT_FALSE(met());
    EXPECT_TRUE(std::async(std::launch::async, met).get());
    runs_.remove_driven();
    const auto met_later = [this]() { return conflict(written_, 2).has_value(); };
    EXPECT_FALSE(std::async(std::launch::async, met_later).get());
}
