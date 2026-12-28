/**************************************************************************/
/* replay_recordings.hpp                                                  */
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
 * @file replay_recordings.hpp
 * @brief Declares ReplayRecordings, what layer 2 recorded for one plan and what it refused.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/README.md
 */

#pragma once

#include <memory>
#include <utility>

#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/replay_payback.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Holds what layer 2 recorded for one plan: one step, several steps as one launch,
         *        what recording cost it, and why it never replays or launches one step at a time.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class ReplayRecordings final
        {
            public:
                /** @brief Returns the recording of one step, or null before one is kept. */
                [[nodiscard]] RecordedSteps* step() const noexcept
                {
                    return step_.get();
                }

                /** @brief Returns the recording of several steps as one launch, or null. */
                [[nodiscard]] RecordedSteps* launch() const noexcept
                {
                    return launch_.get();
                }

                /** @brief Returns why the plan never replays, a string literal, or null. */
                [[nodiscard]] const char* refusal() const noexcept
                {
                    return refusal_;
                }

                /** @brief Tells whether recording a launch failed, so each launch runs one step. */
                [[nodiscard]] bool is_launch_refused() const noexcept
                {
                    return launch_refused_;
                }

                /**
                 * @brief Tells whether a reuse rebound the plan's nodes since the recordings were
                 *        settled, so they may hold work the nodes no longer submit.
                 */
                [[nodiscard]] bool is_rebound() const noexcept
                {
                    return rebound_;
                }

                /** @brief Tells whether the plan was reused since it was composed. */
                [[nodiscard]] bool was_reused() const noexcept
                {
                    return reused_;
                }

                /**
                 * @brief Returns the account of what recording the plan cost and its replays saved.
                 */
                [[nodiscard]] ReplayPayback& payback() noexcept
                {
                    return payback_;
                }

                /** @brief Keeps @p recorded as the plan's recording of one step. */
                void keep_step(std::unique_ptr<RecordedSteps> recorded) noexcept
                {
                    step_ = std::move(recorded);
                }

                /** @brief Keeps @p recorded as the plan's recording of one launch. */
                void keep_launch(std::unique_ptr<RecordedSteps> recorded) noexcept
                {
                    launch_ = std::move(recorded);
                }

                /** @brief Marks the plan as never replaying, for @p reason, a string literal. */
                void refuse(const char* reason) noexcept
                {
                    refusal_ = reason;
                }

                /** @brief Marks recording a launch as failed until the recordings are dropped. */
                void refuse_launch() noexcept
                {
                    launch_refused_ = true;
                }

                /**
                 * @brief Keeps both recordings for a reuse that rebound the plan's nodes, which
                 *        the next replayed run settles before it submits; a failed launch is
                 *        forgotten, since it failed on the old work.
                 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
                 */
                void mark_rebound() noexcept
                {
                    rebound_ = true;
                    reused_ = true;
                    launch_refused_ = false;
                }

                /** @brief Marks the recordings kept as replaying the plan's current work. */
                void mark_settled() noexcept
                {
                    rebound_ = false;
                }

                /** @brief Drops the recording of one step, so the next replayed run records it again. */
                void drop_step() noexcept
                {
                    step_.reset();
                }

                /** @brief Drops the recording of one launch, so the next launch records it again. */
                void drop_launch() noexcept
                {
                    launch_.reset();
                }

                /**
                 * @brief Drops both recordings and a failed launch, which hold the old work, so
                 *        the next replayed run records again; a refusal stays.
                 */
                void drop() noexcept
                {
                    step_.reset();
                    launch_.reset();
                    launch_refused_ = false;
                    rebound_ = false;
                }

                /** @brief Drops everything, the refusal too, for a plan composed anew. */
                void clear() noexcept
                {
                    drop();
                    refusal_ = nullptr;
                    reused_ = false;
                    payback_ = ReplayPayback{};
                }

            private:
                std::unique_ptr<RecordedSteps> step_;   /**< One step, or null. */
                std::unique_ptr<RecordedSteps> launch_; /**< Several steps a launch, or null. */
                const char* refusal_ = nullptr;         /**< Why the plan never replays, or null. */
                bool launch_refused_ = false;           /**< Whether recording a launch failed. */
                bool rebound_ = false;                  /**< Whether a reuse rebound the nodes since the last settle. */
                bool reused_ = false;                   /**< Whether the plan was reused since it was composed. */
                ReplayPayback payback_; /**< What recording cost and replaying saved. */
        };

    } // namespace Graph
} // namespace SushiRuntime
