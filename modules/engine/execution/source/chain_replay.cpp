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

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/device/queue_flavour.hpp>
#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/refreshable_steps.hpp>
#include <SushiRuntime/graph/replay_recordings.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>
#include <SushiRuntime/sycl/backend_name.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/submit_form.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/execution_log_category.hpp>
#include <SushiRuntime/execution/launch_budget.hpp>
#include <SushiRuntime/execution/lane_plan.hpp>
#include <SushiRuntime/execution/raced_steps.hpp>
#include <SushiRuntime/execution/replay_cost_source.hpp>
#include <SushiRuntime/execution/replay_costs.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>

#include "explicit_recorded_graph.hpp"
#include "lane_candidates.hpp"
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

            /** @brief Names the reason a plan stays on layer 1 after a replay of it failed. */
            constexpr const char* K_REPLAY_FAILED = "a replay of the plan failed";

#if SR_HAS_SYCL_GRAPH
            /** @brief Names the reason a plan stays on layer 1 after its recording threw. */
            constexpr const char* K_RECORDING_FAILED = "recording or finalizing the command graph threw";

            /**
             * @brief Names the reason a plan stops replaying after reuses kept making it record
             *        again.
             */
            constexpr const char* K_RECORDING_UNPAID =
                "its reuses made it record again before its replays paid for it";

            /** @brief Lists the drivers' backends layer 2 was verified on; see is_replay_backend(). */
            constexpr sycl::backend K_REPLAY_BACKENDS[] = {Internal::SYCL::K_CUDA_BACKEND,
                                                           Internal::SYCL::K_OPENCL_BACKEND};

            /**
             * @brief Returns whether layer 2 was verified on @p backend: one of K_REPLAY_BACKENDS, or
             *        the CPU backend a toolchain runs itself.
             */
            constexpr bool is_replay_backend(sycl::backend backend) noexcept
            {
                for (const sycl::backend verified : K_REPLAY_BACKENDS)
                    if (verified == backend)
                        return true;
                return Internal::SYCL::is_host_backend(backend);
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
             * @brief Records @p copies steps of the plan with its first lane candidate, racing the
             *        others on the plan's own steps, or on one in-order lane when the device refuses
             *        the node-by-node recording.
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
                    std::vector<LanePlan> plans = lane_candidates(context, graph, queue);
                    std::vector<const char*> names;
                    names.reserve(plans.size());
                    for (const LanePlan& plan : plans)
                        names.push_back(name_of(plan.layout));
                    RacedSteps::Recorder record = [&devices = context.devices(), queue, order,
                                                   plans = std::move(plans), copies, updatable,
                                                   &collector](std::size_t candidate)
                    {
                        return std::make_unique<ExplicitRecordedGraph>(
                            devices, queue, order, plans[candidate], copies, updatable, collector);
                    };
                    RacedSteps::Recording first = record(0);
                    if (names.size() == 1)
                        return first;
                    return std::make_unique<RacedSteps>(std::move(first), std::move(names), std::move(record),
                                                        context.execution_engine().clock());
                }
                catch (const sycl::exception& refused)
                {
                    SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                                "Recording a plan of {} nodes node by node failed: {}; it is recorded on one "
                                "in-order lane.",
                                order.size(), refused.what());
                }
                return std::make_unique<QueueRecordedChain>(context.devices(), queue, order, copies,
                                                            collector);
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
             * @brief Returns whether @p recorded, when there is one, holds the work its nodes
             *        dispatch now.
             */
            bool is_kept(Internal::Graph::RecordedSteps* recorded)
            {
                return recorded == nullptr || recorded->is_current();
            }

            /**
             * @brief Returns what replaying one step of @p nodes nodes saves over submitting each
             *        of them, at least zero, as if they were recorded on one lane.
             */
            double saved_step_ns(const ReplayCosts& costs, std::size_t nodes) noexcept
            {
                const double count = static_cast<double>(nodes);
                const double replayed_ns =
                    std::max(costs.launch_ns, costs.gap_ns + count * costs.node_ns);
                return std::max(count * costs.submit_ns - replayed_ns, 0.0);
            }

            /**
             * @brief Closes the account of a plan whose recordings went stale, and returns whether
             *        recording it keeps costing more than its replays save.
             */
            bool never_pays(RuntimeContext& context, Internal::Graph::ChainPlan& chain,
                            sycl::queue& queue)
            {
                const std::optional<ReplayCosts> costs = context.replay_costs().costs_on(queue);
                return costs &&
                       chain.replay.payback().close(saved_step_ns(*costs, chain.order.size()));
            }

            /**
             * @brief Settles both recordings of a plan a reuse rebound: each is kept, refreshed or
             *        dropped, so the run replays the nodes' current work; a plan whose recordings
             *        never pay drops both and stops replaying.
             */
            void settle_recordings(RuntimeContext& context, Internal::Graph::ChainPlan& chain,
                                   sycl::queue& queue)
            {
                Profile::Collector& collector = context.profile_collector();
                SR_ZONE(collector, "chain.settle");
                Internal::Graph::ReplayRecordings& replay = chain.replay;
                const std::size_t nodes = chain.order.size();
                replay.mark_settled();
                if (is_kept(replay.step()) && is_kept(replay.launch()))
                    return;
                if (never_pays(context, chain, queue))
                {
                    SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY,
                                 "A plan of {} nodes replays no more: {}.", nodes,
                                 K_RECORDING_UNPAID);
                    replay.drop();
                    replay.refuse(K_RECORDING_UNPAID);
                    return;
                }
                const Clock& clock = context.execution_engine().clock();
                const std::uint64_t started_ns = clock.now_ns();
                if (replay.step() != nullptr && !settle(*replay.step(), collector, nodes))
                    replay.drop_step();
                if (replay.launch() != nullptr && !settle(*replay.launch(), collector, nodes))
                    replay.drop_launch();
                replay.payback().add_recording(clock.now_ns() - started_ns);
            }

            /**
             * @brief Records @p copies steps of the plan, adds the time it took to the plan's
             *        account and returns the recording, or what recording threw as an error.
             */
            Result<std::unique_ptr<Internal::Graph::RecordedSteps>>
            record_on_account(RuntimeContext& context, Internal::Graph::CompiledGraph& graph,
                              sycl::queue& queue, std::size_t copies)
            {
                const Clock& clock = context.execution_engine().clock();
                const std::uint64_t started_ns = clock.now_ns();
                std::unique_ptr<Internal::Graph::RecordedSteps> recording;
                Result<void> recorded = SYCL::translate_exceptions(
                    [&context, &graph, &queue, copies, &recording]()
                    {
                        recording = record_steps(context, graph, queue, copies);
                    });
                if (!recorded)
                    return make_error(std::move(recorded.error()));
                graph.chain.replay.payback().add_recording(clock.now_ns() - started_ns);
                return recording;
            }

#endif // SR_HAS_SYCL_GRAPH

            /** @brief Returns why one chained node cannot be recorded, or null when it can. */
            const char* node_refusal(const Node& node) noexcept
            {
                const bool is_body =
                    node.execution_mode() == Internal::Scheduler::Task::ExecutionMode::Host;
                if (is_body && node.submit_form != SubmitForm::Fixed)
                    return "a node is a task body that does not promise to submit the same work at "
                           "every run";
                if (is_body && !node.metadata.orders_after_dependencies)
                    return "a node is a task body that does not promise to order its work after "
                           "the events it is handed";
                switch (node.submit_form)
                {
                    case SubmitForm::Fixed:
                    case SubmitForm::DeviceSized:
                        return nullptr;
                    case SubmitForm::LateWindow:
                        return node.bindings_ == nullptr
                            ? "a late-bound node holds no controls a recording can read"
                            : nullptr;
                    case SubmitForm::StepBound:
                        break;
                }
                return "a node reads host state at submit that may change between steps, such as a State's fields";
            }

            /**
             * @brief Returns whether layer 2 runs on the device of @p queue, one of an unverified
             *        backend only when @p settings allow it.
             *
             * Without the oneAPI graph extension it returns false and does not ask @p queue for its
             * device.
             */
            bool queue_replays(const RuntimeSettings& settings, const sycl::queue& queue) noexcept
            {
#if SR_HAS_SYCL_GRAPH
                const sycl::device device = queue.get_device();
                return settings.replay_unverified_backends ? records_graphs(device)
                                                           : replays_on(device);
#else
                static_cast<void>(settings);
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
         * @brief Returns whether a device records command graphs; a SYCL implementation without the
         *        extension records on none.
         */
        bool records_graphs(const sycl::device& device) noexcept
        {
#if SR_HAS_SYCL_GRAPH
            try
            {
                return device.has(sycl::aspect::ext_oneapi_limited_graph);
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
         * @brief Returns whether layer 2 runs on a device by default.
         *
         * An OpenCL driver without command buffers refuses every recording, so the backend alone
         * does not settle it.
         */
        bool replays_on(const sycl::device& device) noexcept
        {
#if SR_HAS_SYCL_GRAPH
            return is_replay_backend(device.get_backend()) && records_graphs(device);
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
            if (replay.step() != nullptr && !replay.is_rebound())
                return true;
            if (replay.refusal() != nullptr)
                return false;

            sycl::queue& queue = context.devices().queue(
                chain.queue_index, Internal::Device::QueueFlavour{true, false});
#if SR_HAS_SYCL_GRAPH
            if (replay.is_rebound())
                settle_recordings(context, chain, queue);
            if (replay.step() != nullptr)
                return true;
            if (replay.refusal() != nullptr)
                return false;
#endif
            const char* refusal = replay_refusal(graph);
            if (refusal == nullptr && !queue_replays(context.settings(), queue))
                refusal = "layer 2 was not verified on the device's backend, or its driver has no command graphs";
            if (refusal != nullptr)
            {
                SR_LOG_DEBUG(K_EXECUTION_LOG_CATEGORY, "The plan runs as a chain, not replayed: {}.", refusal);
                replay.refuse(refusal);
                return false;
            }

#if SR_HAS_SYCL_GRAPH
            SR_ZONE(context.profile_collector(), "chain.prepare");
            Result<std::unique_ptr<Internal::Graph::RecordedSteps>> recorded =
                record_on_account(context, graph, queue, 1);
            if (!recorded)
            {
                SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                            "Recording the plan of {} nodes as a command graph failed: {}; it runs as a chain "
                            "until it is compiled or composed again.",
                            chain.order.size(), recorded.error().message);
                replay.refuse(K_RECORDING_FAILED);
                return false;
            }
            replay.keep_step(std::move(recorded.value()));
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
            const std::size_t steps = launch_steps(chain, context.settings().replay_launch_nodes);
            if (replay.is_launch_refused() || steps < 2)
                return false;

#if SR_HAS_SYCL_GRAPH
            const Internal::Device::QueueFlavour untimed_in_order{true, false};
            sycl::queue& queue = context.devices().queue(chain.queue_index, untimed_in_order);
            SR_ZONE(context.profile_collector(), "chain.prepare_launch");
            Result<std::unique_ptr<Internal::Graph::RecordedSteps>> recorded =
                record_on_account(context, graph, queue, steps);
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
            replay.keep_launch(std::move(recorded.value()));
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
            : recordings_(graph.chain.replay),
              collector_(context.profile_collector()),
              queue_(context.devices().queue(graph.chain.queue_index, Internal::Device::QueueFlavour{true, false})),
              window_(context.device_access_gate()),
              run_mark_(context.execution_engine())
        {

        }

        /**
         * @brief Drains the queue unless finish() already did, logs the errors it held, and
         *        withdraws a plan whose replay failed from layer 2.
         */
        ChainReplay::~ChainReplay()
        {
            if (!finished_)
            {
                // wait_and_throw() takes the queue's asynchronous errors off it.
                const Result<void> drained = SYCL::translate_exceptions(
                    [this]()
                    {
                        queue_.wait_and_throw();
                    });
                has_failed_ = has_failed_ || !drained;
                if (!drained)
                    SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                                "Device error while draining an abandoned replay: {}",
                                drained.error().message);
            }
            if (!has_failed_)
                return;
            SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                        "A replay of a plan failed; the plan runs as a chain until it is compiled "
                        "or composed again.");
            recordings_.drop();
            recordings_.refuse(K_REPLAY_FAILED);
        }

        /**
         * @brief Submits one replay of the recording that runs @p steps steps, without waiting.
         */
        Result<void> ChainReplay::submit(std::size_t steps, std::size_t before_drain)
        {
            SR_ZONE(collector_, "chain.replay");
            Internal::Graph::RecordedSteps* recorded =
                steps == 1 ? recordings_.step() : recordings_.launch();
            SR_ASSERT(recorded != nullptr && recorded->steps() == steps,
                      "A launch of several steps runs the launch recording prepare_launch_steps() kept.");
            launched_several_ = launched_several_ || steps != 1;
            recordings_.payback().add_steps(steps);
            Result<void> submitted = SYCL::translate_exceptions(
                [this, recorded, before_drain]()
                {
                    recorded->submit(queue_, before_drain);
                });
            has_failed_ = has_failed_ || !submitted;
            return submitted;
        }

        /**
         * @brief Blocks until every submitted step has finished.
         */
        Result<void> ChainReplay::wait()
        {
            SR_ZONE(collector_, "chain.wait");
            Result<void> waited = SYCL::translate_exceptions(
                [this]()
                {
                    queue_.wait_and_throw();
                });
            has_failed_ = has_failed_ || !waited;
            return waited;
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

        /**
         * @brief Returns the statistics of the recording this run replayed.
         */
        ReplayStatistics ChainReplay::statistics() const
        {
            return (launched_several_ ? recordings_.launch() : recordings_.step())->statistics();
        }

    } // namespace Execution
} // namespace SushiRuntime
