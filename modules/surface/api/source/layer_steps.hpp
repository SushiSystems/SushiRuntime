/**************************************************************************/
/* layer_steps.hpp                                                        */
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
 * @file layer_steps.hpp
 * @brief Declares run_layer_steps(), which drives the steps of a blocking run on one layer.
 * @see modules/surface/api/source/step_layers.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/api/detail/step_run.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>
#include <SushiRuntime/report/run_report.hpp>

namespace SushiRuntime
{
    /** @brief Declares the engine types this header names only by reference. */
    namespace Internal::Execution
    {
        class ExecutionEngine;
        class RuntimeContext;
    }

    namespace Detail
    {
        /** @brief Holds what the steps of a blocking run came to. */
        struct SteppedRun
        {
            std::size_t steps = 0;   /**< The number of steps run. */
            /** @brief The recording replayed; its defaults on every other layer. */
            ReplayStatistics replay;
            /** @brief Whether a cancel kept a step, or a node of the last one, from running. */
            bool is_cut_short = false;
        };

        /**
         * @brief Runs the steps of a blocking run on @p layer from this thread, and stops at a
         *        cancel, which it reads before each step or launch.
         * @param keep_going Asked with the completed steps before each step run on its own.
         * @param fixed_steps The step count of a run whose @p sync is StepSync::AtEnd.
         * @return The steps run and the recording replayed, or the fault a step recorded.
         * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
         */
        [[nodiscard]] Result<SteppedRun> run_layer_steps(
            ExecutionLayer layer, const StepTarget& target, StepPredicate keep_going,
            Internal::Execution::RuntimeContext& context, Internal::Execution::ExecutionEngine& engine,
            StepSync sync, std::size_t fixed_steps);
    } // namespace Detail
} // namespace SushiRuntime
