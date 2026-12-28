/**************************************************************************/
/* scheduled_batch_run.hpp                                                */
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
 * @file scheduled_batch_run.hpp
 * @brief Declares ScheduledBatchRun, a batch the engine's worker threads step.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#pragma once

#include <vector>

#include <SushiRuntime/api/detail/step_run.hpp>
#include <SushiRuntime/core/result.hpp>

#include "batch_run.hpp"

namespace SushiRuntime
{
    /** @brief Declares the engine types this header names only by reference. */
    namespace Internal::Execution
    {
        class ExecutionEngine;
    }

    namespace Detail
    {
        /**
         * @brief Runs a batch as one sequence of the engine, each step after the one before ended.
         * @see modules/engine/execution/README.md
         */
        class ScheduledBatchRun final : public BatchRun
        {
            public:
                /**
                 * @brief Binds the engine the sequence is submitted to; it outlives this object.
                 */
                explicit ScheduledBatchRun(Internal::Execution::ExecutionEngine& engine) noexcept;

                [[nodiscard]] Result<void> start(std::vector<BatchStep>& batch) override;
                [[nodiscard]] bool has_ended() override;
                [[nodiscard]] Result<void> finish() override;
                [[nodiscard]] bool was_cut_short() const noexcept override;

            private:
                /** @brief The engine the sequence runs on. */
                Internal::Execution::ExecutionEngine& engine_;
        };
    } // namespace Detail
} // namespace SushiRuntime
