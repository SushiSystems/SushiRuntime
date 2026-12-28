/**************************************************************************/
/* replay_submitter.cpp                                                   */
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
 * @file replay_submitter.cpp
 * @brief Implements ReplaySubmitter: how many steps a launch runs, then the replays.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#include "replay_submitter.hpp"

#include <cstddef>

#include <SushiRuntime/execution/launch_budget.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            /**
             * @brief Returns the steps a launch of the plan runs, after recording it; one when
             *        @p pipelined steps fill no launch or the recording failed.
             */
            std::size_t recorded_launch(Internal::Execution::RuntimeContext& context,
                                        Internal::Graph::CompiledGraph& plan, std::size_t pipelined)
            {
                const std::size_t steps = Internal::Execution::launch_steps(
                    plan.chain, context.settings().replay_launch_nodes);
                const bool launches = steps > 1 && pipelined >= steps &&
                                      Internal::Execution::prepare_launch_steps(context, plan);
                return launches ? steps : 1;
            }
        } // namespace

        ReplaySubmitter::ReplaySubmitter(Internal::Execution::RuntimeContext& context,
                                         Internal::Graph::CompiledGraph& plan,
                                         std::size_t pipelined)
            : steps_per_launch_(recorded_launch(context, plan, pipelined)), replay_(context, plan)
        {
        }

        std::size_t ReplaySubmitter::steps_per_launch() const noexcept
        {
            return steps_per_launch_;
        }

        Result<void> ReplaySubmitter::submit(const StepLaunch& launch)
        {
            return replay_.submit(launch.steps, launch.before_drain);
        }

        Result<void> ReplaySubmitter::wait()
        {
            return replay_.wait();
        }

        Result<void> ReplaySubmitter::finish()
        {
            return replay_.finish();
        }

        ReplayStatistics ReplaySubmitter::statistics() const
        {
            return replay_.statistics();
        }
    } // namespace Detail
} // namespace SushiRuntime
