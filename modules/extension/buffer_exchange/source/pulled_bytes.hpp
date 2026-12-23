/**************************************************************************/
/* pulled_bytes.hpp                                                       */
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
 * @file pulled_bytes.hpp
 * @brief Declares PulledBytes, the bytes of one buffer version in the order a pull sends them.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

#include "copy_blocks.hpp"
#include "input_route.hpp"
#include "task_route.hpp"
#include "task_routes.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Copies a buffer version block by block for a task in flight that reads it, and
         *        hands the bytes out in the pieces a pull sends.
         *
         * When that task ends, another one of the worker that reads the version takes over.
         */
        class PulledBytes final
        {
            public:
                /**
                 * @brief Looks for a task that reads the version and copies nothing.
                 * @param buffers Outlives the object, as do the routes and the blocks.
                 * @param worker The worker that asked.
                 */
                PulledBytes(const SharedBuffers& buffers, const TaskRoutes& routes,
                            CopyBlocks& blocks, PeerID worker, GlobalHandle id,
                            std::uint32_t version);

                /** @brief Returns what was asked for; its size is 0 when no task reads it. */
                [[nodiscard]] const BufferHandle& wanted() const noexcept
                {
                    return wanted_;
                }

                /** @brief Returns the position of the next byte inside the buffer. */
                [[nodiscard]] std::uint64_t offset() const noexcept
                {
                    return offset_;
                }

                /**
                 * @brief Copies the next bytes into @p out.
                 * @param out As long as the bytes that are left, or shorter; empty only checks.
                 * @return False when no task in flight reads the version, or its copy was refused.
                 */
                [[nodiscard]] bool take(span<std::byte> out);

            private:
                /** @brief Finds a task that reads the version when the one at hand has ended. */
                [[nodiscard]] bool has_reader();

                /** @brief Copies the bytes at offset_ out of the buffer for a task that reads them. */
                [[nodiscard]] bool copy(span<std::byte> out);

                /**
                 * @brief Fills the block with the bytes at offset_, if there is one and more bytes
                 *        are left than @p next.
                 * @return False when the copy was refused.
                 */
                [[nodiscard]] bool read_ahead(std::size_t next);

                /// @brief The buffers copied from.
                const SharedBuffers& buffers_;

                /// @brief The tasks a copy may be made for.
                const TaskRoutes& routes_;

                /// @brief Hands out the block.
                CopyBlocks& blocks_;

                /// @brief The worker that asked.
                const PeerID worker_;

                /// @brief The id and version asked for, and the buffer's size.
                BufferHandle wanted_;

                /// @brief The task the bytes are copied for; null when none reads the version.
                std::shared_ptr<TaskRoute> reader_;

                /// @brief That task's input; null when none reads the version.
                const InputRoute* input_ = nullptr;

                /// @brief The bytes copied ahead of the pieces; no memory until the first are.
                CopyBlock block_;

                /// @brief The bytes of the block that were not handed out.
                span<std::byte> ahead_;

                /// @brief The position of the next byte inside the buffer.
                std::uint64_t offset_ = 0;
        };
    } // namespace Distributed
} // namespace SushiRuntime
