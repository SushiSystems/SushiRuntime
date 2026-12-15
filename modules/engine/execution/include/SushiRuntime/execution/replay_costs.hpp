/**************************************************************************/
/* replay_costs.hpp                                                       */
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
 * @file replay_costs.hpp
 * @brief Declares ReplayCosts, what a device takes to replay a recorded graph, in nanoseconds.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Holds the costs a lane planner predicts a replayed step with, in nanoseconds.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        struct ReplayCosts
        {
            double launch_ns = 0.0; /**< The shortest step: one graph launch, whatever it holds. */
            double node_ns = 0.0;   /**< One node of one wave after the node before it on its lane. */
            double edge_ns = 0.0;   /**< The wait a node adds for a predecessor on another lane. */
            double lane_ns = 0.0;   /**< One lane more at launch. */
            double join_ns = 0.0;   /**< Each edge from another lane past the first into one node. */
        };

    } // namespace Execution
} // namespace SushiRuntime
