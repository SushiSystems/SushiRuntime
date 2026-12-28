/**************************************************************************/
/* batch_steps.hpp                                                        */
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
 * @file batch_steps.hpp
 * @brief Declares the step prelude of a batch entry and the reset of a batch's counts.
 * @see modules/surface/api/source/step_layers.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <vector>

#include <SushiRuntime/api/detail/step_run.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /**
         * @brief Readies one step of a batch entry: rearms its plan, advances the States the
         *        step before wrote, writes the entry's counts and runs the graph's hooks. What a
         *        hook or a provider throws is kept on the entry and cancels the run.
         * @param owner The BatchStep of the entry.
         * @pre The counts of the entry before were resolved by every step of it that started.
         * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
         */
        void prepare_batch_step(void* owner, std::size_t step);

        /** @brief Returns every count of a batch to its own source. */
        void clear_batch_counts(const std::vector<BatchStep>& batch) noexcept;
    } // namespace Detail
} // namespace SushiRuntime
