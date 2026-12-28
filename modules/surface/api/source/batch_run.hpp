/**************************************************************************/
/* batch_run.hpp                                                          */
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
 * @file batch_run.hpp
 * @brief Declares BatchRun, the one pending run a batch of graphs is.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#pragma once

#include <vector>

#include <SushiRuntime/core/result.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        struct BatchStep;

        /**
         * @brief Runs the steps of a batch as one pending run, on the layers its entries name.
         * @see modules/surface/api/source/step_layers.md
         */
        class BatchRun
        {
            public:
                virtual ~BatchRun() = default;

                /**
                 * @brief Starts every step of @p batch in list order and waits for none; called
                 *        once.
                 * @pre @p batch stays where it is until finish() returns.
                 * @return Nothing, or why no step started. A step that fails is told by finish().
                 */
                [[nodiscard]] virtual Result<void> start(std::vector<BatchStep>& batch) = 0;

                /**
                 * @brief Returns whether finish() would return at once; any thread may call it.
                 * @pre start() returned a value, and finish() has not returned.
                 */
                [[nodiscard]] virtual bool has_ended() = 0;

                /**
                 * @brief Waits for every step that started; called once.
                 * @pre start() returned a value.
                 * @return Nothing, or the first failure of a step.
                 */
                [[nodiscard]] virtual Result<void> finish() = 0;

                /**
                 * @brief Returns whether a cancel kept a step of the batch, or a node of one, from
                 *        running.
                 * @pre finish() has returned.
                 */
                [[nodiscard]] virtual bool was_cut_short() const noexcept = 0;

            protected:
                BatchRun() = default;
                BatchRun(const BatchRun&) = delete;
                BatchRun& operator=(const BatchRun&) = delete;
                BatchRun(BatchRun&&) = delete;
                BatchRun& operator=(BatchRun&&) = delete;
        };
    } // namespace Detail
} // namespace SushiRuntime
