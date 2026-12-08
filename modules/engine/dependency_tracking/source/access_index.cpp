/**************************************************************************/
/* access_index.cpp                                                       */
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
 * @file access_index.cpp
 * @brief Inserts accesses into the treap of AccessIndex and keeps its subtree ends.
 * @author Mustafa Garip
 */

#include <SushiRuntime/dependency_tracking/access_index.hpp>

#include <algorithm>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        namespace
        {
            /** @brief Mixes a sequence number into a heap priority with SplitMix64. */
            std::uint64_t priority_of(std::uint64_t sequence) noexcept
            {
                std::uint64_t z = sequence + 0x9E3779B97F4A7C15ull;
                z = (z ^ (z >> 30)) * 0xBF58476D1CE4E5B9ull;
                z = (z ^ (z >> 27)) * 0x94D049BB133111EBull;
                return z ^ (z >> 31);
            }

            /** @brief Recomputes the largest end under a node from its children. */
            void refresh(AccessNode* node) noexcept
            {
                std::size_t largest = node->end;
                if (node->left)
                    largest = std::max(largest, node->left->subtree_end);
                if (node->right)
                    largest = std::max(largest, node->right->subtree_end);
                node->subtree_end = largest;
            }

            /** @brief Splits a treap into the accesses that start before @p key and the rest. */
            void split(AccessNode* tree, std::size_t key, AccessNode*& before, AccessNode*& rest) noexcept
            {
                if (!tree)
                {
                    before = nullptr;
                    rest = nullptr;
                    return;
                }

                if (tree->region.offset < key)
                {
                    split(tree->right, key, tree->right, rest);
                    before = tree;
                }
                else
                {
                    split(tree->left, key, before, tree->left);
                    rest = tree;
                }
                refresh(tree);
            }

            /** @brief Inserts an entry under @p root and returns the new root. */
            AccessNode* insert_into(AccessNode* root, AccessNode* entry) noexcept
            {
                if (!root)
                    return entry;

                if (entry->priority > root->priority)
                {
                    split(root, entry->region.offset, entry->left, entry->right);
                    refresh(entry);
                    return entry;
                }

                if (entry->region.offset < root->region.offset)
                    root->left = insert_into(root->left, entry);
                else
                    root->right = insert_into(root->right, entry);
                refresh(root);
                return root;
            }
        }

        /** @brief Adds an access to the treap, keyed by its start offset. */
        void AccessIndex::insert(AccessNode* entry) noexcept
        {
            entry->end = end_of(entry->region);
            entry->subtree_end = entry->end;
            entry->priority = priority_of(entry->sequence);
            entry->left = nullptr;
            entry->right = nullptr;
            root_ = insert_into(root_, entry);
        }

        /** @brief Drops the root, which forgets every access. */
        void AccessIndex::clear() noexcept
        {
            root_ = nullptr;
        }

        /** @brief Returns the region's end as BufferRegion::end() defines it. */
        std::size_t AccessIndex::end_of(const SushiRuntime::BufferRegion& region) noexcept
        {
            return region.end();
        }
    } // namespace Internal::Graph
} // namespace SushiRuntime
