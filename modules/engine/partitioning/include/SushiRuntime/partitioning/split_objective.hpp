/**************************************************************************/
/* split_objective.hpp                                                    */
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
 * @file split_objective.hpp
 * @brief Declares SplitObjective, the port that prices a plan under the work-sharing setting and judges a cut.
 * @see docs/design/GLOBAL_HANDLE/WORK_SHARING.md
 * @author Mustafa Garip
 */

#pragma once

#include <optional>
#include <vector>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /** @brief Holds the busy time of one executor in a plan and the power it draws while busy. */
        struct ExecutorBusy
        {
            double seconds = 0.0;              /**< Seconds the executor is busy. */
            std::optional<double> power_watts; /**< Watts drawn while busy; empty when nobody stated it. */
        };

        /** @brief Holds what one plan costs: its step time and the busy time of each executor. */
        struct SplitOutcome
        {
            double step_seconds = 0.0;        /**< Modelled seconds of the step. */
            std::vector<ExecutorBusy> busy;   /**< One entry per executor. */
        };

        /** @brief Prices a plan under one work-sharing setting and judges whether a cut is taken. */
        class SplitObjective
        {
            public:
                /** @brief Destroys the objective. */
                virtual ~SplitObjective() = default;

                /** @brief Returns what outcome costs under this objective; infinity when it cannot be priced. */
                [[nodiscard]] virtual double cost_of(const SplitOutcome& outcome) const = 0;

                /** @brief Returns whether the plan with split is taken over the plan without it, whole. */
                [[nodiscard]] virtual bool is_accepted(const SplitOutcome& whole, const SplitOutcome& split) const = 0;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
