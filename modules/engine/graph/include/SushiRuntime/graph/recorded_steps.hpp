/**************************************************************************/
/* recorded_steps.hpp                                                     */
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
 * @file recorded_steps.hpp
 * @brief Declares RecordedSteps, the recorded steps a chainable plan replays.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/README.md
 */

#pragma once

#include <cstddef>
#include <sycl/sycl.hpp>

#include <SushiRuntime/report/replay_statistics.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        class RefreshableSteps;

        /**
         * @brief Holds steps of a plan recorded as one command graph; the plan's ChainPlan owns it.
         * @see docs/design/GRAPH_REPLAY/README.md
         */
        class RecordedSteps
        {
            public:
                /** @brief Frees the recorded graph and the host words it reads. */
                virtual ~RecordedSteps() = default;

                /** @brief Returns how many steps of the plan one submission runs, at least one. */
                [[nodiscard]] virtual std::size_t steps() const noexcept = 0;

                /**
                 * @brief Submits the recorded steps to @p queue without waiting for them, once the
                 *        submission before has read the host words this one rewrites.
                 * @param before_drain Submissions the run makes before it waits, this one counted.
                 * @pre Every submission of this recording goes to @p queue.
                 * @throws What waiting for the submission before or submitting throws.
                 */
                virtual void submit(sycl::queue& queue, std::size_t before_drain) = 0;

                /**
                 * @brief Tells whether every recorded node still submits the type and bytes it
                 *        submitted when recorded, so the recording replays the plan's work as it is.
                 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
                 */
                [[nodiscard]] virtual bool is_current() = 0;

                /**
                 * @brief Returns the refresh of a recording that can record the plan's work again
                 *        into its executable graph, or null when only a new recording can.
                 */
                [[nodiscard]] virtual RefreshableSteps* refreshable() noexcept
                {
                    return nullptr;
                }

                /** @brief Returns what a run that replays this recording reports of it. */
                [[nodiscard]] virtual ReplayStatistics statistics() const
                {
                    return {};
                }

            protected:
                RecordedSteps() = default;
                RecordedSteps(const RecordedSteps&) = delete;
                RecordedSteps& operator=(const RecordedSteps&) = delete;
                RecordedSteps(RecordedSteps&&) = delete;
                RecordedSteps& operator=(RecordedSteps&&) = delete;
        };

    } // namespace Graph
} // namespace SushiRuntime
