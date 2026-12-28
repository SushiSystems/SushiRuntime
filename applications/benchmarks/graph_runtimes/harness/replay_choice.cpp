/**************************************************************************/
/* replay_choice.cpp                                                      */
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
 * @file replay_choice.cpp
 * @brief Implements the names of the layouts a replay row asks for.
 * @author Mustafa Garip
 */

#include "replay_choice.hpp"

#include <cstdlib>

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Starts the name of a stated lane count. */
        constexpr const char K_LANES_PREFIX[] = "lanes_";

        /** @brief Is the length of K_LANES_PREFIX. */
        constexpr std::size_t K_LANES_PREFIX_LENGTH = sizeof(K_LANES_PREFIX) - 1;

        /** @brief Is the largest lane count a name may state. */
        constexpr unsigned long K_MOST_LANES = 4096;

        /** @brief Lists the layouts of the ablation, the runtime's own choice first. */
        constexpr ReplayLayout K_ABLATION[] = {
            {ReplayLayoutKind::Raced, 0},     {ReplayLayoutKind::Predicted, 0},
            {ReplayLayoutKind::EveryEdge, 0}, {ReplayLayoutKind::OneLane, 0},
            {ReplayLayoutKind::Lanes, 2},     {ReplayLayoutKind::Lanes, 4},
            {ReplayLayoutKind::Lanes, 8},     {ReplayLayoutKind::Lanes, 16},
        };
    } // namespace

    std::string layout_name(const ReplayLayout& layout)
    {
        switch (layout.kind)
        {
            case ReplayLayoutKind::Raced: return "raced";
            case ReplayLayoutKind::Predicted: return "predicted";
            case ReplayLayoutKind::OneLane: return "one_lane";
            case ReplayLayoutKind::EveryEdge: return "every_edge";
            case ReplayLayoutKind::Lanes: break;
        }
        return K_LANES_PREFIX + std::to_string(layout.lanes);
    }

    std::optional<ReplayLayout> parse_layout(const std::string& name)
    {
        for (const ReplayLayout& known : K_ABLATION)
            if (layout_name(known) == name)
                return known;
        if (name.rfind(K_LANES_PREFIX, 0) != 0)
            return std::nullopt;
        const std::string digits = name.substr(K_LANES_PREFIX_LENGTH);
        if (digits.empty() || digits.find_first_not_of("0123456789") != std::string::npos)
            return std::nullopt;
        const unsigned long lanes = std::strtoul(digits.c_str(), nullptr, 10);
        if (lanes == 0 || lanes > K_MOST_LANES)
            return std::nullopt;
        return ReplayLayout{ReplayLayoutKind::Lanes, static_cast<std::uint32_t>(lanes)};
    }

    std::vector<ReplayLayout> layouts_to_run(const std::string& chosen, Workload workload)
    {
        if (chosen != "all")
        {
            const std::optional<ReplayLayout> named = parse_layout(chosen);
            return named ? std::vector<ReplayLayout>{*named} : std::vector<ReplayLayout>{};
        }
        if (!runs_nodes_side_by_side(workload))
            return {ReplayLayout{}};
        return std::vector<ReplayLayout>(std::begin(K_ABLATION), std::end(K_ABLATION));
    }
} // namespace GraphRuntimes
