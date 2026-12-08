/**************************************************************************/
/* energy_objective.cpp                                                   */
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
 * @file energy_objective.cpp
 * @brief Defines energy_of() and EnergyObjective.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/energy_objective.hpp>

#include <limits>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        std::optional<double> energy_of(const std::vector<ExecutorBusy>& busy)
        {
            double joules = 0.0;
            for (const ExecutorBusy& executor : busy)
            {
                if (executor.seconds <= 0.0)
                    continue;
                if (!executor.power_watts)
                    return std::nullopt;
                joules += *executor.power_watts * executor.seconds;
            }
            return joules;
        }

        double EnergyObjective::cost_of(const SplitOutcome& outcome) const
        {
            return energy_of(outcome.busy).value_or(std::numeric_limits<double>::infinity());
        }

        bool EnergyObjective::is_accepted(const SplitOutcome& whole, const SplitOutcome& split) const
        {
            return cost_of(split) < cost_of(whole);
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
