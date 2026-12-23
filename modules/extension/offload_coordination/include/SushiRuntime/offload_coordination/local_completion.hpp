/**************************************************************************/
/* local_completion.hpp                                                   */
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
 * @file local_completion.hpp
 * @brief Declares LocalCompletion, which records what a node that ran on the master wrote.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Distributed
    {
        class ProducerTable;
        class SharedBuffers;

        /**
         * @brief Raises the version of each shared buffer a local node wrote and names the node.
         *
         * It owns no lock and no state of its own; any thread may call it.
         */
        class SUSHIRUNTIME_API LocalCompletion final
        {
            public:
                /** @brief Builds the recorder over bricks that outlive it. */
                LocalCompletion(SharedBuffers& buffers, ProducerTable& producers) noexcept;

                LocalCompletion(const LocalCompletion&) = delete;
                LocalCompletion& operator=(const LocalCompletion&) = delete;
                LocalCompletion(LocalCompletion&&) = delete;
                LocalCompletion& operator=(LocalCompletion&&) = delete;

                /**
                 * @brief Records the writes of a node that ended here and clears its attempts.
                 *
                 * A node with live lists raises the handles in live_writes, any other the ones
                 * OffloadMarker::mark() kept. A node without an OffloadState costs one null check.
                 */
                void complete(Internal::Graph::Node& node) noexcept;

            private:
                /** @brief Records @p node as the producer of the versions in @p written. */
                void record(Internal::Graph::Node& node,
                            SushiRuntime::span<const BufferHandle> written) noexcept;

                /** @brief Records @p node as the producer of the current versions of @p writes. */
                void record_live(Internal::Graph::Node& node,
                                 const std::vector<GlobalHandle>& writes) noexcept;

                /// @brief Holds the version of each shared buffer.
                SharedBuffers& buffers_;

                /// @brief Keeps the producer of each version.
                ProducerTable& producers_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
