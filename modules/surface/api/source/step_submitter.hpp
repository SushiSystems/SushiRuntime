/**************************************************************************/
/* step_submitter.hpp                                                     */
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
 * @file step_submitter.hpp
 * @brief Declares StepSubmitter, which submits the steps of one plan in order from one thread.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief Names the steps one submission runs. */
        struct StepLaunch
        {
                std::size_t first = 0; /**< Zero-based index of its first step in the run. */
                std::size_t steps = 1; /**< The steps it runs, at least one. */
                /** @brief Submissions until the next wait, this one counted. */
                std::size_t before_drain = 1;
        };

        /**
         * @brief Submits the steps of one plan from the calling thread, each after the one before.
         * @see modules/surface/api/source/step_layers.md
         */
        class StepSubmitter
        {
            public:
                virtual ~StepSubmitter() = default;

                /**
                 * @brief Returns the steps a whole launch runs; one where every step goes alone.
                 */
                [[nodiscard]] virtual std::size_t steps_per_launch() const noexcept = 0;

                /**
                 * @brief Submits the steps of @p launch without waiting for them.
                 * @pre launch.steps is one or steps_per_launch(), and the host is ready for each.
                 * @return Nothing, or what a submission threw, as an error.
                 */
                [[nodiscard]] virtual Result<void> submit(const StepLaunch& launch) = 0;

                /** @brief Waits for every submitted step; returns the first error of one. */
                [[nodiscard]] virtual Result<void> wait() = 0;

                /** @brief Waits as wait() does and ends the run; called once. */
                [[nodiscard]] virtual Result<void> finish() = 0;

                /** @brief Returns the recording replayed; the defaults where none was. */
                [[nodiscard]] virtual ReplayStatistics statistics() const = 0;

            protected:
                StepSubmitter() = default;
                StepSubmitter(const StepSubmitter&) = delete;
                StepSubmitter& operator=(const StepSubmitter&) = delete;
                StepSubmitter(StepSubmitter&&) = delete;
                StepSubmitter& operator=(StepSubmitter&&) = delete;
        };

        /**
         * @brief Returns the next submission of a run that has @p left steps to submit before it
         *        waits: a whole launch while one fits, then one step at a time.
         * @param first Index of the next step.
         * @pre @p left is one or more.
         */
        [[nodiscard]] inline StepLaunch next_launch(const StepSubmitter& run, std::size_t first,
                                                    std::size_t left) noexcept
        {
            const std::size_t whole = run.steps_per_launch();
            const std::size_t steps = left >= whole ? whole : 1;
            return StepLaunch{first, steps, left / steps};
        }
    } // namespace Detail
} // namespace SushiRuntime
