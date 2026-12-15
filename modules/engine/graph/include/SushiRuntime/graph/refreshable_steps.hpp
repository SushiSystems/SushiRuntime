/**************************************************************************/
/* refreshable_steps.hpp                                                  */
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
 * @file refreshable_steps.hpp
 * @brief Declares RefreshableSteps, a recording that updates its executable graph in place.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Records a reused plan's work again into a recording's executable graph, with the
         *        recording's dependencies, so the plan replays it without finalizing a new graph.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class RefreshableSteps
        {
            public:
                /**
                 * @brief Records the plan's current work and updates the executable graph with it.
                 * @pre No replay of the recording is in flight.
                 * @return Whether the graph holds the plan's work; false, with nothing changed, when
                 *         the work is of a shape an update cannot take, so it is recorded anew.
                 * @throws What recording or updating throws; the recording is unusable then.
                 */
                [[nodiscard]] virtual bool refresh() = 0;

            protected:
                RefreshableSteps() = default;
                ~RefreshableSteps() = default;
                RefreshableSteps(const RefreshableSteps&) = delete;
                RefreshableSteps& operator=(const RefreshableSteps&) = delete;
                RefreshableSteps(RefreshableSteps&&) = delete;
                RefreshableSteps& operator=(RefreshableSteps&&) = delete;
        };

    } // namespace Graph
} // namespace SushiRuntime
