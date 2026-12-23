/**************************************************************************/
/* node_sender.hpp                                                        */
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
 * @file node_sender.hpp
 * @brief Declares NodeSender, which sends a whole node to the worker a decision named.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstddef>
#include <optional>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
        class PlacementMemory;
    }

    namespace Distributed
    {
        class CurrentHandles;
        class ProducerTable;
        class SharedBuffers;
        class TaskSender;
        struct RunOnWorker;

        /**
         * @brief Turns a node into a TASK_DISPATCH: its device here, its versions, its description.
         *
         * It raises the version of the node's outputs and records the task as their producer before
         * the task leaves. It owns no lock and no state of its own; any thread may call it.
         */
        class SUSHIRUNTIME_API NodeSender final
        {
            public:
                /**
                 * @brief Builds a sender over bricks that outlive it.
                 * @param memory Tells the device of this machine a node runs on.
                 */
                NodeSender(SharedBuffers& buffers, const Internal::Graph::PlacementMemory& memory,
                           ProducerTable& producers, TaskSender& sender) noexcept;

                NodeSender(const NodeSender&) = delete;
                NodeSender& operator=(const NodeSender&) = delete;
                NodeSender(NodeSender&&) = delete;
                NodeSender& operator=(NodeSender&&) = delete;

                /**
                 * @brief Sends a node to the worker and the device a decision named.
                 * @param handles The node's current handles; its outputs rise by one version.
                 * @pre The node has an OffloadState, and the directory counted it on the worker.
                 * @return False when the node did not leave: this machine cannot run it either, or
                 *         the send was refused. The caller then keeps the node and frees the slot.
                 */
                [[nodiscard]] bool send(Internal::Graph::Node& node, const RunOnWorker& target,
                                        CurrentHandles& handles);

            private:
                /**
                 * @brief Returns the device of this machine a dispatch here would run a node on, or
                 *        nothing when that dispatch would refuse it.
                 */
                [[nodiscard]] std::optional<std::size_t>
                device_of(const Internal::Graph::Node& node) const;

                /// @brief Holds the version of each shared buffer.
                SharedBuffers& buffers_;

                /// @brief Tells the device of this machine a node runs on.
                const Internal::Graph::PlacementMemory& memory_;

                /// @brief Keeps the producer of each version a task writes.
                ProducerTable& producers_;

                /// @brief Sends the dispatch and owns the node while it is out.
                TaskSender& sender_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
