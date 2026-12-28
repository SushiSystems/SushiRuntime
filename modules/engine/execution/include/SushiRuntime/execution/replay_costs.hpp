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
 * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
 */

#pragma once

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Holds the costs a replayed step is priced with, in nanoseconds: what a launch
         *        takes on the host, what the recorded nodes take on the device, and what a node
         *        costs a run that replays nothing.
         * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
         */
        struct ReplayCosts
        {
            double launch_ns = 0.0; /**< The host's launch of a graph with one root and one sink. */
            double root_ns = 0.0;   /**< What each root past the first adds to a step. */
            double sink_ns = 0.0;   /**< What each sink past the first adds to a step. */
            /** @brief The device's time between two steps, in which no node runs. */
            double gap_ns = 0.0;
            double node_ns = 0.0;   /**< One node of one wave right after a node it continues. */
            /** @brief The wait a node adds for a source another node continues. */
            double edge_ns = 0.0;
            double issue_ns = 0.0;  /**< The shortest time between the starts of two nodes. */
            double submit_ns = 0.0; /**< One node submitted on its own to an in-order queue. */
        };

    } // namespace Execution
} // namespace SushiRuntime
