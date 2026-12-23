/**************************************************************************/
/* buffer_sharing.hpp                                                     */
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
 * @file buffer_sharing.hpp
 * @brief Declares BufferSharing, which shares the master's buffers and withdraws them.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/handle/global_handle.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class ProducerTable;
        class SharedBuffers;
        class Transport;
        class WorkerDirectory;

        /**
         * @brief Puts a buffer the master owns into the shared set and takes a retired one out.
         *
         * It owns no lock and no state of its own; any thread may call it.
         */
        class SUSHIRUNTIME_API BufferSharing final
        {
            public:
                /** @brief Builds it over bricks that outlive it. */
                BufferSharing(SharedBuffers& buffers, ProducerTable& producers,
                              const WorkerDirectory& directory, Transport& transport) noexcept;

                BufferSharing(const BufferSharing&) = delete;
                BufferSharing& operator=(const BufferSharing&) = delete;
                BufferSharing(BufferSharing&&) = delete;
                BufferSharing& operator=(BufferSharing&&) = delete;

                /**
                 * @brief Shares a buffer this machine owns.
                 *
                 * A handle another machine minted is refused with a WARN, so its nodes stay with
                 * their owner.
                 */
                void share(GlobalHandle handle, std::size_t bytes);

                /**
                 * @brief Withdraws a buffer, forgets its producer and tells each worker to drop it.
                 *
                 * A handle that is not shared changes nothing and sends nothing. A worker that is
                 * not told drops the bytes when its cache budget asks for the room.
                 */
                void retire(GlobalHandle handle) noexcept;

            private:
                /// @brief Holds the shared set.
                SharedBuffers& buffers_;

                /// @brief Forgets who wrote a withdrawn buffer.
                ProducerTable& producers_;

                /// @brief Lists the workers to tell.
                const WorkerDirectory& directory_;

                /// @brief Carries BUFFER_RELEASE.
                Transport& transport_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
