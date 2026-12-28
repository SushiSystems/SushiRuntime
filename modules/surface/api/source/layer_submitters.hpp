/**************************************************************************/
/* layer_submitters.hpp                                                   */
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
 * @file layer_submitters.hpp
 * @brief Defines with_submitter_kind(), the one place that says which submitter serves a layer.
 * @author Mustafa Garip
 * @see modules/surface/api/source/step_layers.md
 */

#pragma once

#include <utility>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/execution/chain_run.hpp>
#include <SushiRuntime/execution/host_step_run.hpp>
#include <SushiRuntime/report/run_report.hpp>

#include "replay_submitter.hpp"
#include "single_step_submitter.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief Names a StepSubmitter type to a generic callable, which reads Type. */
        template <class Submitter>
        struct SubmitterKind
        {
                /** @brief The submitter, built from a context, a plan and the steps run unwaited. */
                using Type = Submitter;
        };

        /**
         * @brief Calls @p use with the SubmitterKind that runs a plan on @p layer.
         * @tparam Use Returns one type for every kind.
         * @pre @p layer runs its steps in order, so it is not ExecutionLayer::Scheduler.
         * @return What @p use returned.
         */
        template <class Use>
        decltype(auto) with_submitter_kind(ExecutionLayer layer, Use&& use)
        {
            switch (layer)
            {
                case ExecutionLayer::Host:
                    return std::forward<Use>(use)(
                        SubmitterKind<SingleStepSubmitter<Internal::Execution::HostStepRun>>{});
                case ExecutionLayer::Replay:
                    return std::forward<Use>(use)(SubmitterKind<ReplaySubmitter>{});
                case ExecutionLayer::Chain:
                case ExecutionLayer::Scheduler: break;
            }
            SR_ASSERT(layer == ExecutionLayer::Chain, "The scheduler has no step submitter.");
            return std::forward<Use>(use)(
                SubmitterKind<SingleStepSubmitter<Internal::Execution::ChainRun>>{});
        }
    } // namespace Detail
} // namespace SushiRuntime
