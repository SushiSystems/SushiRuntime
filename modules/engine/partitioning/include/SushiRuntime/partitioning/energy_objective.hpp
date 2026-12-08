/**************************************************************************/
/* energy_objective.hpp                                                   */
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
 * @file energy_objective.hpp
 * @brief Declares energy_of() and EnergyObjective, which takes a cut that lowers the modelled energy.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <optional>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/partitioning/split_objective.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /**
         * @brief Returns the joules of busy: the sum of power times busy time.
         * @return Nothing when an executor busy for a positive time has no stated power.
         */
        [[nodiscard]] SUSHIRUNTIME_API std::optional<double> energy_of(const std::vector<ExecutorBusy>& busy);

        /**
         * @brief Prices a plan by energy_of() its busy times and takes a cut whose energy is smaller.
         *
         * An energy that cannot be summed costs infinity, so an executor with no stated power is never preferred.
         */
        class SUSHIRUNTIME_API EnergyObjective final : public SplitObjective
        {
            public:
                [[nodiscard]] double cost_of(const SplitOutcome& outcome) const override;

                [[nodiscard]] bool is_accepted(const SplitOutcome& whole, const SplitOutcome& split) const override;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
