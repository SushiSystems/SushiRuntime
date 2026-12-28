/**************************************************************************/
/* single_step_submitter.hpp                                              */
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
 * @file single_step_submitter.hpp
 * @brief Defines SingleStepSubmitter, which submits a chained or a hosted run step by step.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>

#include "step_submitter.hpp"

namespace SushiRuntime
{
    /** @brief Declares the engine types this header names only by reference. */
    namespace Internal::Execution
    {
        class RuntimeContext;
    }

    /** @brief Declares the graph types this header names only by reference. */
    namespace Internal::Graph
    {
        struct CompiledGraph;
    }

    namespace Detail
    {
        /**
         * @brief Submits one step at a time to a run that submits its plan's nodes itself.
         * @tparam Run ChainRun or HostStepRun.
         * @see modules/surface/api/source/step_layers.md
         */
        template <class Run>
        class SingleStepSubmitter final : public StepSubmitter
        {
            public:
                /**
                 * @brief Binds a run to @p plan, which must outlive this object; the count of steps
                 *        run unwaited changes nothing, as each is submitted alone.
                 */
                SingleStepSubmitter(Internal::Execution::RuntimeContext& context,
                                    Internal::Graph::CompiledGraph& plan, std::size_t /*pipelined*/)
                    : run_(context, plan)
                {
                }

                [[nodiscard]] std::size_t steps_per_launch() const noexcept override
                {
                    return 1;
                }

                /** @brief Submits the step, stamping its index into the event records. */
                [[nodiscard]] Result<void> submit(const StepLaunch& launch) override
                {
                    return run_.submit_step(static_cast<std::uint32_t>(launch.first));
                }

                [[nodiscard]] Result<void> wait() override
                {
                    return run_.wait();
                }

                [[nodiscard]] Result<void> finish() override
                {
                    return run_.finish();
                }

                [[nodiscard]] ReplayStatistics statistics() const override
                {
                    return {};
                }

            private:
                /** @brief The run the steps go to. */
                Run run_;
        };
    } // namespace Detail
} // namespace SushiRuntime
