/**************************************************************************/
/* in_order_batch_run.hpp                                                 */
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
 * @file in_order_batch_run.hpp
 * @brief Declares InOrderBatchRun, a batch the calling thread submits to one in-order queue.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#pragma once

#include <memory>
#include <optional>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/api/detail/step_run.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>

#include "batch_run.hpp"
#include "step_submitter.hpp"

namespace SushiRuntime
{
    /** @brief Declares the engine types this header names only by reference. */
    namespace Internal::Execution
    {
        class RuntimeContext;
    }

    namespace Detail
    {
        /**
         * @brief Runs a batch as chains and replays on one in-order queue, with no wait of the host
         *        but those of a lane race.
         * @see modules/surface/api/source/step_layers.md
         */
        class InOrderBatchRun final : public BatchRun
        {
            public:
                /**
                 * @brief Binds the context whose queue the steps go to; it outlives this object.
                 */
                explicit InOrderBatchRun(Internal::Execution::RuntimeContext& context) noexcept;

                /** @brief Drains the queue unless finish() did, and logs the errors it held. */
                ~InOrderBatchRun() override = default;

                /**
                 * @brief Submits every step from the calling thread, until a cancel or a failure.
                 * @pre choose_batch_layers() returned true for @p batch.
                 */
                [[nodiscard]] Result<void> start(std::vector<BatchStep>& batch) override;

                [[nodiscard]] bool has_ended() override;
                [[nodiscard]] Result<void> finish() override;
                [[nodiscard]] bool was_cut_short() const noexcept override;

            private:
                /**
                 * @brief Submits the steps of @p entry to @p run, keeping a failure for finish().
                 */
                void submit_entry(StepSubmitter& run, BatchStep& entry);

                /**
                 * @brief Submits the command whose event tells that every step before it ended, or
                 *        waits for them when @p queue refuses it.
                 */
                void mark_end(sycl::queue& queue);

                /** @brief The context the plans run on. */
                Internal::Execution::RuntimeContext& context_;

                /** @brief The run of each entry, in list order; empty once finish() returned. */
                std::vector<std::unique_ptr<StepSubmitter>> runs_;

                /**
                 * @brief The first failure of a submission or of a wait; none while all went well.
                 */
                std::optional<Error> failure_;

                /** @brief The event of the end mark; none once every step ended without one. */
                std::optional<sycl::event> end_;

                /** @brief Whether a cancel left a step of the batch unsubmitted. */
                bool is_cut_short_ = false;
        };
    } // namespace Detail
} // namespace SushiRuntime
