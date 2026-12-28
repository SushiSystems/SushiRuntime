/**************************************************************************/
/* launch_budget.hpp                                                      */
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
 * @file launch_budget.hpp
 * @brief Declares launch_steps(), how many steps of a replayed plan one launch runs.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#pragma once

#include <cstddef>
#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct ChainPlan;
    }

    namespace Internal::Execution
    {
        /**
         * @brief Returns how many steps of a replayed plan one launch runs.
         * @param chain The chain record of a plan replay_refusal() accepted.
         * @param node_budget The nodes one launch records at most.
         * @return @p node_budget over the chain's node count, or 1 when that is under two or a node
         *         reads its window from host words.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        [[nodiscard]] SUSHIRUNTIME_API std::size_t
        launch_steps(const Internal::Graph::ChainPlan& chain, std::size_t node_budget) noexcept;

    } // namespace Execution
} // namespace SushiRuntime
