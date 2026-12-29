/**************************************************************************/
/* replay_choice.hpp                                                      */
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
 * @file replay_choice.hpp
 * @brief Declares ReplayChoice, how a replay row asks for its plan to be recorded.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "workload.hpp"

namespace GraphRuntimes
{
    /**
     * @brief Names how a recording is laid out: the runtime's own choice, or one an ablation fixes.
     */
    enum class ReplayLayoutKind : std::uint8_t
    {
        Raced,     /**< The candidates of the cost model, raced on the plan's own steps. */
        Predicted, /**< The candidate the cost model prices lowest, with no race. */
        OneLane,   /**< Every node after the one before it. */
        EveryEdge, /**< Every dependency of the plan as an edge, and nothing else. */
        Lanes      /**< A stated count of lanes. */
    };

    /** @brief Names a layout; only ReplayLayoutKind::Lanes reads the count. */
    struct ReplayLayout
    {
            ReplayLayoutKind kind = ReplayLayoutKind::Raced; /**< Which layout. */
            std::uint32_t lanes = 0;                         /**< The lanes of a stated count. */
    };

    /** @brief Holds what a replay row asks of the recording. */
    struct ReplayChoice
    {
            ReplayLayout layout;           /**< How the plan is laid out. */
            std::size_t launch_nodes = 16; /**< Nodes a launch of several steps records at most. */
    };

    /**
     * @brief Returns the name @p layout has on the command line and in the CSV, such as lanes_4.
     */
    [[nodiscard]] std::string layout_name(const ReplayLayout& layout);

    /** @brief Returns the layout @p name names, or nothing. */
    [[nodiscard]] std::optional<ReplayLayout> parse_layout(const std::string& name);

    /**
     * @brief Returns the layouts @p workload is run with under the --layout option @p chosen: the
     *        one it names, or every one of the ablation under all.
     *
     * A workload whose plan is one node wide records the same graph under each, so all gives it the
     * runtime's own choice alone.
     * @param chosen A layout's name or all.
     */
    [[nodiscard]] std::vector<ReplayLayout> layouts_to_run(const std::string& chosen,
                                                           Workload workload);
} // namespace GraphRuntimes
