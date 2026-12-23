/**************************************************************************/
/* current_handles.hpp                                                    */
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
 * @file current_handles.hpp
 * @brief Declares CurrentHandles, the shared buffers a node names at the moment it is dispatched.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct OffloadState;
    }

    namespace Distributed
    {
        class SharedBuffers;

        /**
         * @brief Holds the handles a node reads and writes, each at its current version.
         *
         * One thread fills and uses it. Its lists keep their capacity, so a reused object reads
         * the handles of a node without an allocation.
         */
        class SUSHIRUNTIME_API CurrentHandles final
        {
            public:
                /**
                 * @brief Replaces what it holds with the handles of a node, under one lock.
                 *
                 * A double-buffered node names its live lists, any other what
                 * OffloadMarker::mark() kept on it.
                 * @return False, with nothing held, when a buffer is not shared any more or the
                 *         node keeps no handles.
                 */
                [[nodiscard]] bool read(const SharedBuffers& buffers,
                                        const Internal::Graph::OffloadState& state);

                /** @brief Returns the handles the node reads. */
                [[nodiscard]] SushiRuntime::span<const BufferHandle> inputs() const noexcept;

                /** @brief Returns the handles the node writes, for a caller to raise. */
                [[nodiscard]] SushiRuntime::span<BufferHandle> outputs() noexcept;

                /** @brief Returns the bytes of all the buffers the node reads. */
                [[nodiscard]] std::uint64_t input_bytes() const noexcept;

            private:
                /** @brief Resolves the live lists of a double-buffered node. */
                [[nodiscard]] bool read_live(const SharedBuffers& buffers,
                                             const Internal::Graph::OffloadState& state);

                /** @brief Brings the handles kept on a node with fixed buffers up to date. */
                [[nodiscard]] bool read_kept(const SharedBuffers& buffers,
                                             const Internal::Graph::OffloadState& state);

                /// @brief The live handles of a double-buffered node: reads, then writes.
                std::vector<GlobalHandle> listed_;

                /// @brief The current handles: inputs, then outputs.
                std::vector<BufferHandle> handles_;

                /// @brief Counts the leading entries of handles_ that are inputs.
                std::size_t input_count_ = 0;
        };
    } // namespace Distributed
} // namespace SushiRuntime
