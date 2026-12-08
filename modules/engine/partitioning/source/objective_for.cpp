/**************************************************************************/
/* objective_for.cpp                                                      */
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
 * @file objective_for.cpp
 * @brief Defines objective_for().
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/objective_for.hpp>

#include <SushiRuntime/partitioning/energy_objective.hpp>
#include <SushiRuntime/partitioning/time_objective.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        std::shared_ptr<const SplitObjective> objective_for(WorkSharing sharing)
        {
            switch (sharing)
            {
                case WorkSharing::Time:
                    return std::make_shared<const TimeObjective>();
                case WorkSharing::Energy:
                    return std::make_shared<const EnergyObjective>();
                case WorkSharing::Off:
                    break;
            }
            return nullptr;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
