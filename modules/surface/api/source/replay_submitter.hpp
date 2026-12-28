/**************************************************************************/
/* replay_submitter.hpp                                                   */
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
 * @file replay_submitter.hpp
 * @brief Declares ReplaySubmitter, which submits a plan's recordings, several steps a launch.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/execution/chain_replay.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>

#include "step_submitter.hpp"

namespace SushiRuntime
{
    /** @brief Declares the engine types this header names only by reference. */
    namespace Internal::Execution
    {
        class RuntimeContext;
    }

    /** @brief Declares the graph types this header names only by reference. */
    namespace Internal::Graph
    {
        struct CompiledGraph;
    }

    namespace Detail
    {
        /**
         * @brief Replays the recordings of one plan.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class ReplaySubmitter final : public StepSubmitter
        {
            public:
                /**
                 * @brief Binds a replay to @p plan, recording a launch of several steps when the
                 *        run fills one.
                 * @param pipelined Steps the run submits with no wait between them.
                 * @pre prepare_replay() returned true for @p plan, which outlives this object, and
                 *      none of its steps is in flight.
                 */
                ReplaySubmitter(Internal::Execution::RuntimeContext& context,
                                Internal::Graph::CompiledGraph& plan, std::size_t pipelined);

                [[nodiscard]] std::size_t steps_per_launch() const noexcept override;
                [[nodiscard]] Result<void> submit(const StepLaunch& launch) override;
                [[nodiscard]] Result<void> wait() override;
                [[nodiscard]] Result<void> finish() override;
                [[nodiscard]] ReplayStatistics statistics() const override;

            private:
                /** @brief The steps of one launch; set before replay_ marks the run in progress. */
                std::size_t steps_per_launch_;

                /** @brief The replay the steps go to. */
                Internal::Execution::ChainReplay replay_;
        };
    } // namespace Detail
} // namespace SushiRuntime
