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
 * @brief Implements the layer rules: a graph's placement policy, the chain, the replay, a batch.
 * @see modules/surface/api/source/step_layers.md
 * @author Mustafa Garip
 */

#include "layer_choice.hpp"

#include <cstddef>
#include <vector>

#include <SushiRuntime/api/api_log_category.hpp>
#include <SushiRuntime/engine_handles/plan_access.hpp>
#include <SushiRuntime/execution/chain_replay.hpp>
#include <SushiRuntime/execution/host_step_plan.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/placement/run_placement.hpp>
#include <SushiRuntime/placement/run_placement_policy.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/sycl/event_wait.hpp>

#include "partition_measure.hpp"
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
             * @brief Returns whether the graph, its plan and the runtime let the plan run in order.
             */
            bool runs_in_order(const StepTarget& target, const RuntimeContext& context,
                               const CompiledGraph& plan)
            {
                return target.may_chain && plan.chain.chainable &&
                       !context.settings().force_scheduler;
            }

            /**
             * @brief Returns the device layer a run of the plan takes; a replay is recorded here
             *        the first time the plan takes it.
             * @see docs/design/GRAPH_REPLAY/README.md
             */
            ExecutionLayer choose_device_layer(const StepTarget& target, RuntimeContext& context,
                                               CompiledGraph& plan)
            {
                if (!runs_in_order(target, context, plan))
                    return ExecutionLayer::Scheduler;
                // A timed run needs one event per node, which a replay does not give.
                if (!target.may_replay || plan.profiling || context.settings().force_chain)
                    return ExecutionLayer::Chain;
                return Internal::Execution::prepare_replay(context, plan) ? ExecutionLayer::Replay
                                                                          : ExecutionLayer::Chain;
            }

            /**
             * @brief Returns the layer of one entry of an in-order batch; an entry with counts of
             *        its own is chained, since a recording keeps the counts it was made with.
             */
            ExecutionLayer choose_entry_layer(const BatchStep& entry, RuntimeContext& context)
            {
                if (!entry.counts.empty())
                    return ExecutionLayer::Chain;
                return choose_device_layer(entry.target, context, *engine_plan(entry.target.plan));
            }

            /** @brief Returns whether a step of the batch runs before one of @p entry's steps. */
            bool follows_a_step(const BatchStep& entry) noexcept
            {
                return entry.previous != nullptr || entry.steps > 1;
            }

            /**
             * @brief Returns why an entry cannot join a batch on the in-order queue of device
             *        @p device, a string literal, or null when it can.
             */
            const char* in_order_refusal(const BatchStep& entry, const RuntimeContext& context,
                                         std::size_t device)
            {
                const CompiledGraph& plan = *engine_plan(entry.target.plan);
                if (!Internal::SYCL::K_ADVANCES_UNWAITED)
                    return "submitted work advances only while a thread waits for it";
                if (!runs_in_order(entry.target, context, plan))
                    return "a graph's plan does not run as a chain";
                if (plan.chain.queue_index != device)
                    return "its graphs run on two devices";
                // A hook may write what the next step's kernels read, so the host waits for each.
                if (!entry.target.hooks->empty())
                    return "a graph has a hook to call between two steps";
                // A provider may read what the step before wrote, so the host waits first.
                if (follows_a_step(entry) && entry.target.steps->asks_provider(entry.counts))
                    return "a graph has a host provider to ask between two steps";
                if (is_measured(entry.target.partition))
                    return "a graph's partition times the steps of each entry";
                return nullptr;
            }
        } // namespace

        ExecutionLayer choose_run_layer(const StepTarget& target, RuntimeContext& context,
                                        CompiledGraph& plan, std::size_t steps)
        {
            if (target.placement != nullptr && placed_on_host(target, context, plan, steps))
                return ExecutionLayer::Host;
            return choose_device_layer(target, context, plan);
        }

        bool choose_batch_layers(std::vector<BatchStep>& batch, RuntimeContext& context)
        {
            const std::size_t device = engine_plan(batch.front().target.plan)->chain.queue_index;
            for (const BatchStep& entry : batch)
            {
                const char* refusal = in_order_refusal(entry, context, device);
                if (refusal == nullptr)
                    continue;
                SR_LOG_DEBUG(K_API_LOG_CATEGORY,
                             "A batch of {} entries runs on the scheduler, not in order: {}.",
                             batch.size(), refusal);
                return false;
            }
            for (BatchStep& entry : batch)
                entry.layer = choose_entry_layer(entry, context);
            return true;
        }
    } // namespace Detail
} // namespace SushiRuntime
