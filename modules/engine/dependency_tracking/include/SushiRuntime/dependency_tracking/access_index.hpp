/**************************************************************************/
/* access_index.hpp                                                       */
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
 * @file access_index.hpp
 * @brief Declares AccessNode and AccessIndex, an interval index of the accesses of one buffer.
 * @author Mustafa Garip
 * @see modules/engine/dependency_tracking/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/region/buffer_region.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;

        /**
         * @brief Records one access of a buffer as a node of an AccessIndex.
         * @see modules/engine/dependency_tracking/README.md
         */
        struct AccessNode
        {
            Node* task = nullptr;               /**< The node that made the access. */
            bool is_write = false;              /**< True for a write, false for a read. */
            SushiRuntime::BufferRegion region;  /**< Byte interval this access touches. */
            std::uint64_t sequence = 0;         /**< Order of arrival among the buffer's accesses. */
            std::uint64_t position = 0;         /**< Place of the access's node in the order of nodes. */
            std::size_t end = 0;                /**< End of region, saturated at the largest size. */
            std::size_t subtree_end = 0;        /**< Largest end in the subtree rooted here. */
            std::uint64_t priority = 0;         /**< Heap key that keeps the tree balanced. */
            AccessNode* left = nullptr;         /**< Accesses that start before this one. */
            AccessNode* right = nullptr;        /**< Accesses that start at or after this one. */
        };

        /**
         * @brief Keeps accesses ordered by start offset and finds those that may overlap a region.
         * @see modules/engine/dependency_tracking/README.md
         */
        class SUSHIRUNTIME_API AccessIndex final
        {
            public:
                /**
                 * @brief Adds an access whose task, kind, region and sequence are already set.
                 * @pre The caller holds the index alone; the entry is in no index.
                 */
                void insert(AccessNode* entry) noexcept;

                /** @brief Forgets every access; the records stay with their owner. */
                void clear() noexcept;

                /** @brief Reports whether the index holds no access. */
                [[nodiscard]] bool is_empty() const noexcept
                {
                    return root_ == nullptr;
                }

                /**
                 * @brief Calls @p visit on every access whose interval may overlap @p region.
                 * @return The number of index nodes examined, those visited included.
                 * @pre The caller holds the index alone.
                 */
                template <typename Visit>
                std::size_t visit_overlapping(const SushiRuntime::BufferRegion& region,
                                              Visit&& visit) const
                {
                    return visit_from(root_, region.offset, end_of(region), visit);
                }

                /** @brief Returns the end of a region, saturated at the largest size. */
                [[nodiscard]] static std::size_t end_of(const SushiRuntime::BufferRegion& region) noexcept;

            private:
                /**
                 * @brief Visits the accesses under @p node that may overlap [start, end).
                 * @return The number of index nodes examined.
                 */
                template <typename Visit>
                static std::size_t visit_from(const AccessNode* node, std::size_t start,
                                              std::size_t end, Visit& visit)
                {
                    if (!node || node->subtree_end <= start)
                        return 0;

                    std::size_t examined = 1 + visit_from(node->left, start, end, visit);
                    if (node->region.offset < end)
                    {
                        if (node->end > start)
                            visit(*node);
                        examined += visit_from(node->right, start, end, visit);
                    }
                    return examined;
                }

                AccessNode* root_ = nullptr;  /**< Root of the treap, or none. */
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
