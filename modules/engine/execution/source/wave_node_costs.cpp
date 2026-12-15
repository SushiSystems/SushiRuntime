/**************************************************************************/
/* wave_node_costs.cpp                                                    */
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
 * @file wave_node_costs.cpp
 * @brief Implements WaveNodeCosts, node costs counted in waves of resident work-items.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include <SushiRuntime/execution/wave_node_costs.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/report/dispatch_width.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        WaveNodeCosts::WaveNodeCosts(const std::vector<std::size_t>& widths, double node_ns, std::uint64_t wave)
        {
            const std::uint64_t resident = std::max<std::uint64_t>(wave, 1);
            costs_.reserve(widths.size());
            for (const std::size_t width : widths)
            {
                const bool known = width != K_WIDTH_UNKNOWN && width != 0;
                const std::uint64_t waves = known ? (static_cast<std::uint64_t>(width) + resident - 1) / resident : 1;
                costs_.push_back(node_ns * static_cast<double>(waves));
            }
        }

        double WaveNodeCosts::node_ns(std::size_t position) const
        {
            return costs_[position];
        }

    } // namespace Execution
} // namespace SushiRuntime
