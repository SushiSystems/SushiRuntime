/**************************************************************************/
/* single_device_check.hpp                                                */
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
 * @file single_device_check.hpp
 * @brief Declares all_nodes_on_single_device, the shared single-device fast-path predicate.
 * @see modules/engine/graph/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/handle/handle_status.hpp>
#include <SushiRuntime/handle/memory_space_id.hpp>
#include <SushiRuntime/memory/residency_reader.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/handle_location.hpp>
#include <SushiRuntime/task/node.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Returns whether every node and buffer stays on @p default_device without overrides,
         *        splits, late bindings, or valid copies on another space.
         * @return True when GraphPartition::place and plan_region_coherence can take the fast path.
         */
        [[nodiscard]] inline bool
        all_nodes_on_single_device(const std::vector<sushi_ptr<Node>>& nodes,
                                   std::size_t default_device,
                                   bool has_placement_rules,
                                   const Internal::Memory::ResidencyReader& buffer_homes) noexcept
        {
            if (has_placement_rules)
                return false;

            const MemorySpaceID target_space = device_memory_space(default_device);
            if (target_space.value() >= 64u)
                return false;
            const std::uint64_t target_bit = std::uint64_t{1} << target_space.value();

            const auto regions_on_target = [&](const std::vector<BufferRegion>& regions) noexcept -> bool
            {
                for (const BufferRegion& region : regions)
                {
                    if (!region.valid() || region.base.is_null())
                        continue;
                    if (has_flags(region.base.flags(), HandleFlags::Borrowed) ||
                        has_flags(region.base.flags(), HandleFlags::HostOnly))
                        return false;

                    const Internal::Memory::EntryView view = buffer_homes.inspect(region.base);
                    if (view.status != HandleStatus::Ok)
                        return false;
                    if (view.home != target_space || view.valid_spaces != target_bit)
                        return false;
                }
                return true;
            };

            for (const sushi_ptr<Node>& node : nodes)
            {
                if (!node)
                    return false;
                if (node->stated_placement().has_value())
                    return false;
                if (node->declared_split != nullptr || node->placed_split != nullptr)
                    return false;
                if (node->bindings_ != nullptr)
                    return false;
                if (!regions_on_target(node->io_reads_) || !regions_on_target(node->io_writes_))
                    return false;
            }
            return true;
        }
    } // namespace Internal::Graph
} // namespace SushiRuntime
