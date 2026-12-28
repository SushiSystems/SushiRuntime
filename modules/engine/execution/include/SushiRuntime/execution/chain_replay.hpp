/**************************************************************************/
/* chain_replay.hpp                                                       */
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
 * @file chain_replay.hpp
 * @brief Declares ChainReplay, which replays a chained plan's recorded steps.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#pragma once

#include <cstddef>
#include <optional>
#include <sycl/sycl.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/replay_recordings.hpp>
#include <SushiRuntime/execution/chained_run_mark.hpp>
#include <SushiRuntime/memory/device_access_scope.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        class RuntimeContext;

        /**
         * @brief Returns why a chained plan's nodes cannot be recorded as one command graph.
         * @param graph A plan whose chain.chainable is true.
         * @return A string literal naming the first refusal, or null when every node records.
         * @see docs/design/GRAPH_REPLAY/README.md
         */
        [[nodiscard]] SUSHIRUNTIME_API const char*
        replay_refusal(const Internal::Graph::CompiledGraph& graph) noexcept;

        /**
         * @brief Returns whether a device records command graphs: whether it reports the oneAPI
         *        graph extension, whatever its backend.
         * @see docs/design/GRAPH_REPLAY/README.md
         */
        [[nodiscard]] SUSHIRUNTIME_API bool records_graphs(const sycl::device& device) noexcept;

        /**
         * @brief Returns whether layer 2 runs on a device by default: one records_graphs() admits
         *        of a backend layer 2 was verified on.
         * @see docs/design/GRAPH_REPLAY/README.md
         */
        [[nodiscard]] SUSHIRUNTIME_API bool replays_on(const sycl::device& device) noexcept;

        /**
         * @brief Settles once per plan whether a chained plan replays, recording its step the
         *        first time.
         * @param graph A plan whose chain.chainable is true.
         * @return Whether graph.chain.replay.step() holds the plan's recorded step.
         * @pre No run of the plan is in flight.
         * @see docs/design/GRAPH_REPLAY/README.md
         */
        [[nodiscard]] SUSHIRUNTIME_API bool prepare_replay(RuntimeContext& context,
                                                           Internal::Graph::CompiledGraph& graph);

        /**
         * @brief Records once per plan launch_steps() copies of its step as one command graph.
         * @param graph A plan prepare_replay() returned true for.
         * @return Whether graph.chain.replay.launch() holds the recording; false when one launch
         *         runs one step or the recording failed.
         * @pre No run of the plan is in flight.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        [[nodiscard]] SUSHIRUNTIME_API bool
        prepare_launch_steps(RuntimeContext& context, Internal::Graph::CompiledGraph& graph);

        /**
         * @brief Replays a plan's recorded steps from the calling thread, one submission per
         *        step or per launch of several.
         * @see modules/engine/execution/source/chain_replay.md
         */
        class SUSHIRUNTIME_API ChainReplay
        {
            public:
                /**
                 * @brief Binds the run to the plan's untimed in-order queue and marks it in progress.
                 * @param graph A plan prepare_replay() returned true for; must outlive this object,
                 *        and keep its recordings while it lives.
                 */
                ChainReplay(RuntimeContext& context, Internal::Graph::CompiledGraph& graph);

                /**
                 * @brief Drains the queue unless finish() already did, logs the errors it held,
                 *        and ends the run for ExecutionEngine::run_in_progress().
                 *
                 * After an error of the run it drops the plan's recordings and refuses the plan, so
                 * prepare_replay() returns false until the plan is compiled or composed again.
                 */
                ~ChainReplay();

                ChainReplay(const ChainReplay&) = delete;
                ChainReplay& operator=(const ChainReplay&) = delete;
                ChainReplay(ChainReplay&&) = delete;
                ChainReplay& operator=(ChainReplay&&) = delete;

                /**
                 * @brief Submits @p steps steps without waiting for them: the recorded step when
                 *        @p steps is one, the plan's launch recording otherwise.
                 * @param before_drain Submissions the run makes before it waits, this one counted.
                 * @pre @p steps is one, or the steps of the launch prepare_launch_steps() kept.
                 * @return Nothing, or what RecordedSteps::submit() threw, as an error.
                 */
                [[nodiscard]] Result<void> submit(std::size_t steps, std::size_t before_drain);

                /**
                 * @brief Blocks until every submitted step has finished.
                 * @return Nothing, or the first error the queue held.
                 */
                [[nodiscard]] Result<void> wait();

                /**
                 * @brief Waits once for the whole run; the run is over when this returns.
                 * @return What wait() returns.
                 */
                [[nodiscard]] Result<void> finish();

                /**
                 * @brief Returns the statistics of the recording this run replayed: the launch
                 *        recording's once it launched several steps, the recorded step's otherwise.
                 */
                [[nodiscard]] ReplayStatistics statistics() const;

            private:
                /** @brief The plan's recordings and their account. */
                Internal::Graph::ReplayRecordings& recordings_;
                /** @brief Whether the run launched several steps at once. */
                bool launched_several_ = false;
                /** @brief Whether a submission or a wait of the run returned an error. */
                bool has_failed_ = false;
                Profile::Collector& collector_;   /**< The context's collector this run's zones record into. */
                sycl::queue& queue_;              /**< Untimed in-order queue on the plan's device. */
                bool finished_ = false;           /**< Whether finish() drained the queue. */
                Internal::Memory::DeviceAccessScope window_; /**< Keeps the device gate open while the run lives. */
                ChainedRunMark run_mark_;         /**< The run's mark; last, so it outlasts the drain. */
        };

    } // namespace Execution
} // namespace SushiRuntime
