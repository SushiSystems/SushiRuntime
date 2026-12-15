/**************************************************************************/
/* layer_choice.cpp                                                       */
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
 * @file layer_choice.cpp
 * @brief Implements choose_run_layer(): the graph's placement policy, then the layer rules.
 * @see modules/surface/api/source/step_layers.md
 * @author Mustafa Garip
 */

#include "layer_choice.hpp"

#include <SushiRuntime/api/api_log_category.hpp>
#include <SushiRuntime/execution/chain_replay.hpp>
#include <SushiRuntime/execution/host_step_plan.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/placement/run_placement.hpp>
#include <SushiRuntime/placement/run_placement_policy.hpp>
#include <SushiRuntime/profile/profile.hpp>

#include "run_description_builder.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            using Internal::Execution::RuntimeContext;
            using Internal::Graph::CompiledGraph;

            /**
             * @brief Returns whether the graph's policy places this run on the host and the plan
             *        can run there; a refused plan is logged and stays on the device.
             * @pre target.placement is not null.
             * @see docs/design/LAYERED_EXECUTION/RUN_PLACEMENT.md
             */
            bool placed_on_host(const StepTarget& target, RuntimeContext& context,
                                const CompiledGraph& plan, std::size_t steps)
            {
                SR_ZONE(context.profile_collector(), "run.placement");
                if (target.placement->place(describe_run(plan, steps)) != RunPlacement::Host)
                    return false;
                const char* refusal = Internal::Execution::host_step_refusal(plan, context);
                if (refusal == nullptr)
                    return true;
                SR_LOG_DEBUG(K_API_LOG_CATEGORY,
                             "A run its policy placed on the host runs on the device: {}.", refusal);
                return false;
            }

            /**
             * @brief Returns the device layer a blocking run of the plan takes; a replay is
             *        recorded here the first time the plan takes it.
             * @see docs/design/GRAPH_REPLAY/README.md
             */
            ExecutionLayer choose_device_layer(const StepTarget& target, RuntimeContext& context,
                                               CompiledGraph& plan)
            {
                const Internal::Execution::RuntimeSettings& settings = context.settings();
                if (!target.may_chain || !plan.chain.chainable || settings.force_scheduler)
                    return ExecutionLayer::Scheduler;
                // A timed run needs one event per node, which a replay does not give.
                if (!target.may_replay || plan.profiling || settings.force_chain)
                    return ExecutionLayer::Chain;
                return Internal::Execution::prepare_replay(context, plan) ? ExecutionLayer::Replay
                                                                          : ExecutionLayer::Chain;
            }
        } // namespace

        ExecutionLayer choose_run_layer(const StepTarget& target, RuntimeContext& context,
                                        CompiledGraph& plan, std::size_t steps)
        {
            if (target.placement != nullptr && placed_on_host(target, context, plan, steps))
                return ExecutionLayer::Host;
            return choose_device_layer(target, context, plan);
        }
    } // namespace Detail
} // namespace SushiRuntime
