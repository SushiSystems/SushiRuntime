/**************************************************************************/
/* cached_instance.hpp                                                    */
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
 * @file cached_instance.hpp
 * @brief Declares CachedInstance, one buffer's memory in one memory space, and what it holds.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <cstdint>
#include <list>

#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/handle/memory_space_id.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Names what the memory of an instance holds. */
        enum class InstanceContent : std::uint8_t
        {
            Unwritten, /**< No version: the memory is new, or a kernel or a copy is to fill it. */
            Pulling,   /**< The first next_offset bytes of its version; more chunks are to come. */
            Valid,     /**< Every byte of its version. */
            TimedOut,  /**< Part of its version: no chunk came within a waiter's idle timeout. */
            Aborted,   /**< Part of its version: the pull was broken off. */
            Cancelled  /**< Part of its version: the cache was cleared during the pull. */
        };

        /**
         * @brief Holds one allocation of a buffer in one memory space and what the cache knows of
         *        it.
         *
         * The cache's mutex guards every field but data, size_bytes, id and space, which stay as
         * they are while the instance is pinned.
         */
        struct CachedInstance
        {
            /** @brief The buffer the memory belongs to. */
            GlobalHandle id;

            /** @brief The memory space of the allocation. */
            MemorySpaceID space;

            /** @brief The allocation; null at size 0. */
            void* data = nullptr;

            /** @brief The size of the allocation. */
            std::uint64_t size_bytes = 0;

            /** @brief The version held or being pulled. */
            std::uint32_t version = 0;

            /** @brief What the memory holds. */
            InstanceContent content = InstanceContent::Unwritten;

            /** @brief The offset the next chunk of a pull must carry. */
            std::uint64_t next_offset = 0;

            /** @brief The leases that pin it. */
            std::uint32_t pins = 0;

            /** @brief Whether it left the table of buffers a job can ask for. */
            bool retired = false;

            /** @brief Its place in the order of use while it is not retired. */
            std::list<CachedInstance*>::iterator recency;

            /** @brief Returns whether it holds every byte of the version a handle names. */
            [[nodiscard]] bool holds(const BufferHandle& handle) const noexcept
            {
                return content == InstanceContent::Valid && version == handle.version &&
                       size_bytes == handle.size_bytes;
            }
        };

    } // namespace Distributed
} // namespace SushiRuntime
