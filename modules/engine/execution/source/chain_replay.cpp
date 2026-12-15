/**************************************************************************/
/* chain_replay.cpp                                                       */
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
 * @file chain_replay.cpp
 * @brief Implements the recording of a chained plan and ChainReplay, which replays it.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#include <SushiRuntime/execution/chain_replay.hpp>

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/device/queue_flavour.hpp>
#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/refreshable_steps.hpp>
#include <SushiRuntime/graph/replay_recordings.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/machine/replay_lanes.hpp>
#include <SushiRuntime/observability/profiling_ledger.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/node_event_record.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/submit_form.hpp>
#include <SushiRuntime/execution/chain_dag.hpp>
#include <SushiRuntime/execution/costed_lane_planner.hpp>
#include <SushiRuntime/execution/every_edge_planner.hpp>
#include <SushiRuntime/execution/execution_log_category.hpp>
#include <SushiRuntime/execution/launch_budget.hpp>
#include <SushiRuntime/execution/lane_plan.hpp>
#include <SushiRuntime/execution/ledger_node_costs.hpp>
#include <SushiRuntime/execution/replay_cost_source.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/single_lane_planner.hpp>
#include <SushiRuntime/execution/wave_node_costs.hpp>

#include "explicit_recorded_graph.hpp"
#include "queue_recorded_chain.hpp"
#include "sycl_graph.hpp"

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            using Internal::Graph::Node;
            using Internal::Graph::SubmitForm;

#if SR_HAS_SYCL_GRAPH
            /** @brief Names the reason a plan stays on layer 1 after its recording threw. */
            constexpr const char* K_RECORDING_FAILED = "recording or finalizing the command graph threw";

            /** @brief Lists the backends layer 2 was verified on; no other backend replays. */
            constexpr sycl::backend K_REPLAY_BACKENDS[] = {sycl::backend::ext_oneapi_cuda,
                                                           sycl::backend::opencl};

            /** @brief Returns whether @p backend is one of K_REPLAY_BACKENDS. */
            constexpr bool is_replay_backend(sycl::backend backend) noexcept
            {
                for (const sycl::backend verified : K_REPLAY_BACKENDS)
                    if (verified == backend)
                        return true;
                return false;
            }

            /** @brief Returns the work-items @p device holds at once: its compute units times a work-group. */
            std::uint64_t resident_items(const sycl::device& device)
            {
                const std::uint64_t units = device.get_info<sycl::info::device::max_compute_units>();
                const std::uint64_t group = device.get_info<sycl::info::device::max_work_group_size>();
                return units * group;
            }

            /** @brief Returns each node's launched width, by its position in @p order. */
            std::vector<std::size_t> widths_of(const std::vector<Node*>& order)
            {
                std::vector<std::size_t> widths;
                widths.reserve(order.size());
                for (const Node* node : order)
                    widths.push_back(node->baked_width);
                return widths;
            }

            /** @brief Returns each node's registration index, by its position in @p order. */
            std::vector<std::uint32_t> registrations_of(const std::vector<Node*>& order)
            {
                std::vector<std::uint32_t> registrations;
                registrations.reserve(order.size());
                for (const Node* node : order)
                    registrations.push_back(node->registration_index);
                return registrations;
            }

            /**
             * @brief Returns the lanes a costed planner chooses for @p dag from the costs of
             *        @p queue's device, or one lane when they are not known.
             */
            LanePlan costed_lanes(RuntimeContext& context, Internal::Graph::CompiledGraph& graph,
                                  sycl::queue& queue, const ChainDag& dag)
            {
                const std::optional<ReplayCosts> costs = context.replay_costs().costs_on(queue);
                if (!costs)
                    return SingleLanePlanner().plan(dag);
                const std::vector<Node*>& order = graph.chain.order;
                const WaveNodeCosts waves(widths_of(order), costs->node_ns, resident_items(queue.get_device()));
                std::vector<NodeEventRecord> records;
                graph.profiling_ledger.collect(records);
                const LedgerNodeCosts measured(records, registrations_of(order), waves);
                return CostedLanePlanner(*costs, measured).plan(dag);
            }

            /**
             * @brief Returns the lanes and edges the plan is recorded with, as the runtime's
             *        replay_lanes setting asks; a plan no wider than one lane takes one.
             */
            LanePlan plan_lanes(RuntimeContext& context, Internal::Graph::CompiledGraph& graph, sycl::queue& queue)
            {
                SR_ZONE(context.profile_collector(), "chain.lanes");
                const ChainDag dag = ChainDag::of(graph.chain.order);
                LanePlan lanes;
                switch (context.settings().replay_lanes)
                {
                    case ReplayLanes::EveryEdge:
                        lanes = EveryEdgePlanner().plan(dag);
                        break;
                    case ReplayLanes::Costed:
                        lanes = dag.width() > 1 ? costed_lanes(context, graph, queue, dag) : SingleLanePlanner().plan(dag);
                        break;
                    case ReplayLanes::Single:
                        lanes = SingleLanePlanner().plan(dag);
                        break;
                }
                SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY,
                             "A plan of {} nodes, {} edges and width {} is recorded as {} edges on {} lanes.",
                             dag.size(), dag.edge_count(), dag.width(), lanes.edge_count(), lanes.lanes);
                return lanes;
            }

            /** @brief Returns whether a graph finalized on @p device may be updated in place. */
            bool updates_on(const sycl::device& device) noexcept
            {
                try
                {
                    return device.has(sycl::aspect::ext_oneapi_graph);
                }
                catch (const sycl::exception&)
                {
                    return false;
                }
            }

            /**
             * @brief Records @p copies steps of the plan with its lane plan, or on one in-order lane
             *        when the device refuses that recording.
             * @throws What a node's command group throws, and what allocating, recording or
             *         finalizing the in-order lane throws.
             */
            std::unique_ptr<Internal::Graph::RecordedSteps> record_steps(RuntimeContext& context,
                                                                         Internal::Graph::CompiledGraph& graph,
                                                                         sycl::queue& queue, std::size_t copies)
            {
                Profile::Collector& collector = context.profile_collector();
                const std::vector<Node*>& order = graph.chain.order;
                // Only a plan reused once is likely to be reused again, so only its graph is updatable.
                const bool updatable = graph.chain.replay.was_reused() && updates_on(queue.get_device());
                try
                {
                    return std::make_unique<ExplicitRecordedGraph>(queue, order, plan_lanes(context, graph, queue),
                                                                   copies, updatable, collector);
                }
                catch (const sycl::exception& refused)
                {
                    SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                                "Recording a plan of {} nodes node by node failed: {}; it is recorded on one "
                                "in-order lane.",
                                order.size(), refused.what());
                }
                return std::make_unique<QueueRecordedChain>(queue, order, copies, collector);
            }

            /**
             * @brief Keeps a recording a reuse left when its nodes dispatch what it holds, refreshes
             *        it when it can, and returns whether it stays.
             */
            bool settle(Internal::Graph::RecordedSteps& recorded, Profile::Collector& collector, std::size_t nodes)
            {
                if (recorded.is_current())
                    return true;
                Internal::Graph::RefreshableSteps* refreshable = recorded.refreshable();
                if (refreshable == nullptr)
                    return false;
                SR_ZONE(collector, "chain.refresh");
                bool refreshed = false;
                const Result<void> updated = SYCL::translate_exceptions([&refreshable, &refreshed]()
                {
                    refreshed = refreshable->refresh();
                });
                if (!updated)
                    SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY,
                                 "Updating the recording of a reused plan of {} nodes failed: {}; it is recorded again.",
                                 nodes, updated.error().message);
                return updated && refreshed;
            }

            /**
             * @brief Settles both recordings of a plan a reuse rebound: each is kept, refreshed or
             *        dropped, so the run replays the nodes' current work.
             */
            void settle_recordings(Profile::Collector& collector, Internal::Graph::ChainPlan& chain)
            {
                SR_ZONE(collector, "chain.settle");
                Internal::Graph::ReplayRecordings& replay = chain.replay;
                const std::size_t nodes = chain.order.size();
                if (replay.step() != nullptr && !settle(*replay.step(), collector, nodes))
                    replay.drop_step();
                if (replay.launch() != nullptr && !settle(*replay.launch(), collector, nodes))
                    replay.drop_launch();
                replay.mark_settled();
            }

#endif // SR_HAS_SYCL_GRAPH

            /** @brief Returns why one chained node cannot be recorded, or null when it can. */
            const char* node_refusal(const Node& node) noexcept
            {
                if (node.execution_mode() == Internal::Scheduler::Task::ExecutionMode::Host)
                    return "a node is a task body, whose submissions a recording is not shown to capture";
                switch (node.submit_form)
                {
                    case SubmitForm::Fixed:
                        return nullptr;
                    case SubmitForm::LateWindow:
                        return (node.bindings_ == nullptr || node.bindings_->device_count != nullptr ||
                                node.bindings_->device_base != nullptr)
                            ? "a late-bound node reads its window from a word a predecessor writes on the device"
                            : nullptr;
                    case SubmitForm::DeviceSized:
                        return "a node is sized from a word a predecessor writes on the device";
                    case SubmitForm::StepBound:
                        break;
                }
                return "a node reads host state at submit that may change between steps, such as a State's fields";
            }

            /**
             * @brief Returns whether layer 2 runs on the backend of @p queue.
             *
             * Without the oneAPI graph extension it returns false and does not ask @p queue for its
             * backend.
             */
            bool queue_replays(const sycl::queue& queue) noexcept
            {
#if SR_HAS_SYCL_GRAPH
                return replays_on(queue.get_device());
#else
                static_cast<void>(queue);
                return false;
#endif
            }
        } // namespace

        /**
         * @brief Returns why a chained plan's nodes cannot be recorded as one command graph.
         */
        const char* replay_refusal(const Internal::Graph::CompiledGraph& graph) noexcept
        {
            if (!graph.chain.chainable)
                return "the plan does not run as a chain";
            for (const Node* node : graph.chain.order)
                if (const char* refused = node_refusal(*node))
                    return refused;
            return nullptr;
        }

        /**
         * @brief Returns whether layer 2 runs on a device: a CUDA or OpenCL one, which the spike
         *        replayed on, whose driver reports the oneAPI graph extension.
         *
         * An OpenCL driver without command buffers refuses every recording, so the backend alone
         * does not settle it. A SYCL implementation without the extension replays on none.
         */
        bool replays_on(const sycl::device& device) noexcept
        {
#if SR_HAS_SYCL_GRAPH
            try
            {
                return is_replay_backend(device.get_backend()) &&
                       device.has(sycl::aspect::ext_oneapi_limited_graph);
            }
            catch (const sycl::exception&)
            {
                return false;
            }
#else
            static_cast<void>(device);
            return false;
#endif
        }

        /**
         * @brief Settles once per plan whether a chained plan replays, recording its step the first
         *        time and settling what a reuse left.
         */
        bool prepare_replay(RuntimeContext& context, Internal::Graph::CompiledGraph& graph)
        {
            Internal::Graph::ChainPlan& chain = graph.chain;
            Internal::Graph::ReplayRecordings& replay = chain.replay;
#if SR_HAS_SYCL_GRAPH
            if (replay.is_rebound())
                settle_recordings(context.profile_collector(), chain);
#endif
            if (replay.step() != nullptr)
                return true;
            if (replay.refusal() != nullptr)
                return false;

            sycl::queue& queue = context.devices().queue(chain.queue_index, Internal::Device::QueueFlavour{true, false});
            const char* refusal = replay_refusal(graph);
            if (refusal == nullptr && !queue_replays(queue))
                refusal = "the device's backend has not replayed a recorded graph in the spike or CI";
            if (refusal != nullptr)
            {
                SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY, "The plan runs as a chain, not replayed: {}.", refusal);
                replay.refuse(refusal);
                return false;
            }

#if SR_HAS_SYCL_GRAPH
            SR_ZONE(context.profile_collector(), "chain.prepare");
            const Result<void> recorded = SYCL::translate_exceptions([&context, &graph, &replay, &queue]()
            {
                replay.keep_step(record_steps(context, graph, queue, 1));
            });
            if (!recorded)
            {
                SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                            "Recording the plan of {} nodes as a command graph failed: {}; it runs as a chain "
                            "until it is compiled or composed again.",
                            chain.order.size(), recorded.error().message);
                replay.refuse(K_RECORDING_FAILED);
                return false;
            }
            return true;
#else
            return false;
#endif
        }

        /**
         * @brief Records once per plan the launch of launch_steps() steps, and reports whether
         *        the plan holds it.
         */
        bool prepare_launch_steps(RuntimeContext& context, Internal::Graph::CompiledGraph& graph)
        {
            Internal::Graph::ChainPlan& chain = graph.chain;
            Internal::Graph::ReplayRecordings& replay = chain.replay;
            if (replay.launch() != nullptr)
                return true;
            const std::size_t steps = launch_steps(chain);
            if (replay.is_launch_refused() || steps < 2)
                return false;

#if SR_HAS_SYCL_GRAPH
            const Internal::Device::QueueFlavour untimed_in_order{true, false};
            sycl::queue& queue = context.devices().queue(chain.queue_index, untimed_in_order);
            SR_ZONE(context.profile_collector(), "chain.prepare_launch");
            const Result<void> recorded = SYCL::translate_exceptions([&context, &graph, &replay, &queue, steps]()
            {
                replay.keep_launch(record_steps(context, graph, queue, steps));
            });
            if (!recorded)
            {
                SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                            "Recording {} steps of a plan of {} nodes as one command graph "
                            "failed: {}; each launch runs one step until the plan is compiled "
                            "or composed again.",
                            steps, chain.order.size(), recorded.error().message);
                replay.refuse_launch();
                return false;
            }
            return true;
#else
            static_cast<void>(context);
            return false;
#endif
        }

        /**
         * @brief Binds the run to the plan's untimed in-order queue and marks it in progress.
         */
        ChainReplay::ChainReplay(RuntimeContext& context, Internal::Graph::CompiledGraph& graph)
            : recorded_(*graph.chain.replay.step()),
              unrolled_(graph.chain.replay.launch()),
              collector_(context.profile_collector()),
              queue_(context.devices().queue(graph.chain.queue_index, Internal::Device::QueueFlavour{true, false})),
              window_(context.device_access_gate()),
              run_mark_(context.execution_engine())
        {

        }

        /**
         * @brief Drains the queue unless finish() already did, and logs the errors it held.
         */
        ChainReplay::~ChainReplay()
        {
            if (finished_)
                return;

            // wait_and_throw() takes the queue's asynchronous errors, so the next run meets none.
            const Result<void> drained = SYCL::translate_exceptions([this]() { queue_.wait_and_throw(); });
            if (!drained)
                SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY, "Device error while draining an abandoned replay: {}",
                            drained.error().message);
        }

        /**
         * @brief Submits one replay of the recording that runs @p steps steps, without waiting.
         */
        Result<void> ChainReplay::submit(std::size_t steps)
        {
            SR_ZONE(collector_, "chain.replay");
            Internal::Graph::RecordedSteps* recorded = steps == 1 ? &recorded_ : unrolled_;
            SR_ASSERT(recorded != nullptr && recorded->steps() == steps,
                      "A launch of several steps runs the launch recording prepare_launch_steps() kept.");
            return SYCL::translate_exceptions([this, recorded]() { recorded->submit(queue_); });
        }

        /**
         * @brief Blocks until every submitted step has finished.
         */
        Result<void> ChainReplay::wait()
        {
            SR_ZONE(collector_, "chain.wait");
            return SYCL::translate_exceptions([this]() { queue_.wait_and_throw(); });
        }

        /**
         * @brief Waits once for the whole run; the run is over when this returns.
         */
        Result<void> ChainReplay::finish()
        {
            Result<void> waited = wait();
            run_mark_.release();
            if (!waited)
                return waited;
            finished_ = true;
            return {};
        }

    } // namespace Execution
} // namespace SushiRuntime
