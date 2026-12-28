/**************************************************************************/
/* launch_budget.cpp                                                      */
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
 * @file launch_budget.cpp
 * @brief Implements launch_steps(), how many steps of a replayed plan one launch runs.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#include <SushiRuntime/execution/launch_budget.hpp>

#include <cstddef>

#include <SushiRuntime/graph/chain_plan.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/submit_form.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        std::size_t launch_steps(const Internal::Graph::ChainPlan& chain,
                                 std::size_t node_budget) noexcept
        {
            const std::size_t nodes = chain.order.size();
            if (nodes == 0 || node_budget / nodes < 2)
                return 1;
            for (const Internal::Graph::Node* node : chain.order)
                if (node->submit_form == Internal::Graph::SubmitForm::LateWindow)
                    return 1;
            return node_budget / nodes;
        }

    } // namespace Execution
} // namespace SushiRuntime
