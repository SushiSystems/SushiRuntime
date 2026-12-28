/**************************************************************************/
/* raced_steps.hpp                                                        */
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
 * @file raced_steps.hpp
 * @brief Declares RacedSteps, which races a plan's candidate recordings on the plan's own steps.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/graph/recorded_steps.hpp>
#include <SushiRuntime/graph/refreshable_steps.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>
#include <SushiRuntime/execution/drift_watch.hpp>
#include <SushiRuntime/execution/lane_race.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Holds several recordings of one plan, records each at its first turn and runs the
         *        plan's submissions on them in LaneRace's order, then on the winner alone.
         *
         * A drift DriftWatch finds and the first run long enough for full bursts start it again.
         * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
         */
        class SUSHIRUNTIME_API RacedSteps final : public Internal::Graph::RecordedSteps,
                                                  public Internal::Graph::RefreshableSteps
        {
            public:
                /** @brief Owns one candidate's recording. */
                using Recording = std::unique_ptr<Internal::Graph::RecordedSteps>;

                /** @brief Records the candidate it is given; throws what recording throws. */
                using Recorder = std::function<Recording(std::size_t)>;

                /** @brief Submissions the first candidate runs before any other is recorded. */
                static constexpr std::size_t K_LEAD = 8;

                /**
                 * @brief Races one candidate per name of @p names, @p first, already recorded, being 0.
                 * @param names String literals; the race's log lines name the candidates by them.
                 * @param record Records another candidate; one it throws a sycl::exception for leaves.
                 * @param clock Outlives this object.
                 * @pre @p names holds two names or more; every candidate runs as many steps as @p first.
                 */
                RacedSteps(Recording first, std::vector<const char*> names, Recorder record, const Clock& clock);

                /** @brief Returns the steps one submission runs, the same for every candidate. */
                [[nodiscard]] std::size_t steps() const noexcept override
                {
                    return steps_;
                }

                /**
                 * @brief Submits the next steps on the candidate whose turn it is, waiting for the
                 *        queue before and after a timed turn, or on the winner once the race is
                 *        decided.
                 * @throws What recording a candidate other than with a sycl::exception, waiting or
                 *         submitting throws.
                 */
                void submit(sycl::queue& queue, std::size_t before_drain) override;

                /** @brief Returns whether every recording kept still holds the plan's work. */
                [[nodiscard]] bool is_current() override;

                /**
                 * @brief Returns this object, whose refresh() refreshes the recordings it keeps.
                 */
                [[nodiscard]] Internal::Graph::RefreshableSteps* refreshable() noexcept override
                {
                    return this;
                }

                /**
                 * @brief Refreshes every recording that is not current, so a reuse keeps the race.
                 * @return False, with nothing changed, when one of them offers no refresh or its
                 *         refresh refuses; every candidate records the same nodes, so the first agrees.
                 * @throws What recording or updating throws; the race is unusable then.
                 */
                [[nodiscard]] bool refresh() override;

                /**
                 * @brief Returns the last winner's statistics with the step time it won with, or
                 *        the first candidate's before a race was decided.
                 */
                [[nodiscard]] ReplayStatistics statistics() const override;

            private:
                /** @brief Holds the submissions one recording runs in a row. */
                struct OpenTurn
                {
                    /** @brief The recording submitted. */
                    Internal::Graph::RecordedSteps* recording = nullptr;
                    std::size_t left = 0; /**< Submissions left of the turn. */
                    bool is_timed = false; /**< Whether the turn is timed. */
                    std::uint64_t started_ns = 0; /**< When a timed turn started. */
                };

                /** @brief Opens the turn of the next submission: the race's, or the winner's. */
                void open_turn(sycl::queue& queue, std::size_t before_drain, bool starts_run);

                /** @brief Opens the race's next turn; returns false once the race is decided. */
                [[nodiscard]] bool open_race_turn(sycl::queue& queue, std::size_t before_drain,
                                                  bool starts_run);

                /**
                 * @brief Opens a turn of the winner: a sample when one is due and fits, else an
                 *        untimed one.
                 */
                void open_winner_turn(sycl::queue& queue, std::size_t before_drain);

                /**
                 * @brief Opens @p submissions submissions of @p recording, timed from a drained
                 *        queue.
                 */
                void open_timed(sycl::queue& queue, Internal::Graph::RecordedSteps& recording,
                                std::size_t submissions);

                /**
                 * @brief Ends the turn whose last submission was made and hands its time to the
                 *        race or the watch.
                 */
                void close_turn(sycl::queue& queue);

                /** @brief Returns @p candidate's recording, recording it first; null when that failed. */
                [[nodiscard]] Internal::Graph::RecordedSteps* recording_for(std::size_t candidate);

                /** @brief Waits for @p queue, keeps the winner, frees the others and logs the race. */
                void settle(sycl::queue& queue);

                /**
                 * @brief Starts another race led by the winner, over the candidates that could be
                 *        recorded.
                 */
                void race_again(const char* reason);

                std::vector<Recording> recordings_;     /**< Each candidate's recording, or null. */
                std::vector<const char*> names_;        /**< Each candidate's name. */
                /** @brief Whether each candidate could not be recorded. */
                std::vector<bool> is_refused_;
                Recorder record_; /**< Records a candidate on its first turn. */
                const Clock& clock_;                    /**< Times the timed turns. */
                LaneRace race_; /**< Orders the turns and keeps their times. */
                DriftWatch watch_; /**< Says when to time the winner and when it drifted. */
                std::size_t steps_;                     /**< Steps one submission runs. */
                std::size_t winner_ = 0; /**< The last race's winner, or the first candidate. */
                /** @brief The time a submission it won with. */
                std::uint64_t winning_ns_ = LaneRace::K_UNTIMED;
                OpenTurn turn_;                         /**< The submissions being made. */
                /** @brief The before_drain a next submission of this run has. */
                std::size_t next_before_drain_ = 0;
                /** @brief Whether the race is decided and its losers freed. */
                bool is_settled_ = false;
                bool is_sample_due_ = false; /**< Whether the winner's next burst is timed. */
                /** @brief Whether longer runs already caused another race. */
                bool was_lengthened_ = false;
        };

    } // namespace Execution
} // namespace SushiRuntime
