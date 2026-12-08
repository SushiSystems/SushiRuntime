/**************************************************************************/
/* fold_node.cpp                                                          */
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
 * @file fold_node.cpp
 * @brief Implements the fold node of a split node.
 * @see modules/engine/coherence/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/coherence/fold_node.hpp>

#include <memory>
#include <utility>
#include <vector>

#include <SushiRuntime/machine/split_join.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/join_device.hpp>
#include <SushiRuntime/task/kernel_pointers.hpp>
#include <SushiRuntime/task/placed_split.hpp>
#include <SushiRuntime/task/split_stage.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief Returns the regions @p node reads followed by those it writes: what the fold reads. */
            [[nodiscard]] std::vector<BufferRegion> fold_reads_of(const Graph::Node& node)
            {
                std::vector<BufferRegion> reads = node.io_reads_;
                reads.insert(reads.end(), node.io_writes_.begin(), node.io_writes_.end());
                return reads;
            }

            /**
             * @brief Returns the device the fold of @p split_node runs on: the one its parts join on, which the plan
             *        names.
             * @pre join_device_of(split_node) holds a device; splice_plan() refuses the node otherwise.
             */
            [[nodiscard]] std::size_t fold_device_of(const Graph::Node& split_node) noexcept
            {
                return *Graph::join_device_of(split_node);
            }

            /** @brief Returns the one-entry split of the fold of @p split_node: its device, the whole axis, its bytes. */
            [[nodiscard]] std::shared_ptr<const Graph::PlacedSplit> fold_split_of(const Graph::Node& split_node)
            {
                const NodeSplit& split = *split_node.declared_split;
                auto fold = std::make_shared<Graph::PlacedSplit>();
                fold->parts.push_back(Graph::SplitDispatchPart{PartExecutor(LocalQueue{fold_device_of(split_node)}),
                                                               SplitPart{split.axis, 0, split.extent, 0, 1}});
                fold->access.push_back(Graph::PlacedSplitAccess{fold_reads_of(split_node), split_node.io_writes_});
                fold->stage = Graph::SplitStage::Join;
                return fold;
            }
        } // namespace

        bool is_fold_node(const Graph::Node& node) noexcept
        {
            return node.placed_split != nullptr && node.placed_split->stage == Graph::SplitStage::Join;
        }

        bool needs_fold_node(const Graph::Node& node) noexcept
        {
            return node.placed_split != nullptr && node.placed_split->stage != Graph::SplitStage::Join &&
                   !node.placed_split->parts.empty() && node.declared_split != nullptr &&
                   node.declared_split->join.kind == JoinKind::Fold;
        }

        Graph::Node* linked_fold_node(const Graph::Node& split_node) noexcept
        {
            Graph::Node* found = nullptr;
            split_node.for_each_successor([&found, &split_node](Graph::Node* successor)
            {
                if (found == nullptr && is_fold_node(*successor) &&
                    successor->declared_split == split_node.declared_split)
                    found = successor;
            });
            return found;
        }

        sushi_ptr<Graph::Node> make_fold_node(const Graph::Node& split_node)
        {
            sushi_ptr<Graph::Node> fold = make_sushi<Graph::Node>();
            fold->metadata = split_node.metadata;
            // The fold is not one of the node's dispatches; the node's cost and timing row stay the parts'.
            fold->metadata.cost.reset();
            fold->mode = split_node.mode;
            fold->submits_device_work_ = true;
            fold->declared_split = split_node.declared_split;
            fold->kernel_addressing = split_node.kernel_addressing;
            if (split_node.kernel_pointers_ != nullptr)
                fold->kernel_pointers_ = std::make_unique<Graph::KernelPointers>(*split_node.kernel_pointers_);
            fold->is_planned_step = true;
            refresh_fold_node(split_node, *fold);
            return fold;
        }

        void refresh_fold_node(const Graph::Node& split_node, Graph::Node& fold)
        {
            fold.placed_split = fold_split_of(split_node);
            fold.io_reads_ = fold.placed_split->access.front().reads;
            fold.io_writes_ = fold.placed_split->access.front().writes;
            fold.place_on(fold_device_of(split_node));
            // A fold refreshed after a dispatch looks its placement up again, on the device it now names.
            fold.locality_checked_ = false;
        }

        void link_fold_node(Graph::Node& split_node, Graph::Node& fold)
        {
            split_node.hand_successors_to(fold);
            split_node.add_successor(&fold);
            fold.in_degree.fetch_add(1, std::memory_order_relaxed);
            auto parts = std::make_shared<Graph::PlacedSplit>(*split_node.placed_split);
            parts->stage = Graph::SplitStage::Parts;
            split_node.placed_split = std::move(parts);
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
