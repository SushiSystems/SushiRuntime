/**************************************************************************/
/* replay_lanes.hpp                                                       */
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
 * @file replay_lanes.hpp
 * @brief Declares ReplayLanes, how a replayed plan's nodes are laid out as concurrent lanes.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstdint>

namespace SushiRuntime
{
    /**
     * @brief Selects how a replayed plan records its nodes: on one lane, on lanes a cost model
     *        chooses, or with every dependency as its own edge.
     * @see modules/foundation/machine/README.md
     */
    enum class ReplayLanes : std::uint8_t
    {
        Costed,   /**< The lane count whose predicted step time is shortest, from the device's measured costs. */
        Single,   /**< One lane: every node after the one before it, in the plan's order. */
        EveryEdge /**< No lanes: every dependency of the plan is an edge of the recorded graph. */
    };
} // namespace SushiRuntime
