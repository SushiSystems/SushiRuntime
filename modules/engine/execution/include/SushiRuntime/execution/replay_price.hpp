/**************************************************************************/
/* replay_price.hpp                                                       */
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
 * @file replay_price.hpp
 * @brief Declares the predicted step time of a recorded plan and the choice of its idle kernels.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
 */

#pragma once

#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/execution/lane_plan.hpp>
#include <SushiRuntime/execution/replay_costs.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Returns the time between two steps of @p plan replayed back to back: the longer of
         *        a launch and the nodes, and the dearer of its further roots and its further sinks.
         *
         * Two plans that record the same nodes, edges, order and idle kernels have one price.
         * @param node_ns The cost of each node, by position.
         * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
         */
        [[nodiscard]] SUSHIRUNTIME_API double replay_price_ns(const LanePlan& plan,
                                                              const std::vector<double>& node_ns,
                                                              const ReplayCosts& costs);

        /**
         * @brief Returns @p plan with the idle kernels at its ends whose price is lowest and that
         *        price as its prediction; a tie keeps fewer kernels.
         *
         * An end is offered an idle kernel only when it has two nodes or more.
         * @param node_ns The cost of each node, by position.
         * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
         */
        [[nodiscard]] SUSHIRUNTIME_API LanePlan with_cheapest_ends(
            LanePlan plan, const std::vector<double>& node_ns, const ReplayCosts& costs);

    } // namespace Internal::Execution
} // namespace SushiRuntime
