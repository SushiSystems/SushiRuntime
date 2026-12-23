/**************************************************************************/
/* shared_buffers.hpp                                                     */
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
 * @file shared_buffers.hpp
 * @brief Declares SharedBuffers, which versions the master's shared buffers and copies their bytes.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <optional>
#include <unordered_map>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>

namespace SushiRuntime
{
    class HandleHomeReader;

    namespace Internal::Memory
    {
        class HostAccess;
    }

    namespace Distributed
    {
        /**
         * @brief Names how read() or write() ended.
         */
        enum class BufferAccessStatus : std::uint8_t
        {
            Ok,         /**< The bytes were copied. */
            Gone,       /**< The id names no shared buffer or no live instance; nothing was copied. */
            OutOfRange, /**< Offset plus length passes the buffer's size; nothing was copied. */
            Failed,     /**< The device refused the copy; the destination is unspecified. */
        };

        /**
         * @brief Gives each shared buffer a version and copies its bytes; a buffer is a GlobalHandle.
         *
         * The wire carries the handle itself. The set keeps no address: a copy asks the
         * HandleHomeReader where the instance is. A copy holds no lock and asks for no version, and
         * unshare() waits for the copies of its buffer that are in progress.
         */
        class SUSHIRUNTIME_API SharedBuffers final
        {
            public:
                /**
                 * @brief Builds an empty set.
                 * @param handles Tells where instances are; outlives the set.
                 * @param access Makes every copy; outlives the set.
                 * @param device_count Devices whose memory space may hold an instance.
                 */
                SharedBuffers(const HandleHomeReader& handles, Internal::Memory::HostAccess& access,
                              std::size_t device_count) noexcept;

                /** @brief Destroys the set; the buffers are not its own. */
                ~SharedBuffers();

                SharedBuffers(const SharedBuffers&) = delete;
                SharedBuffers& operator=(const SharedBuffers&) = delete;
                SharedBuffers(SharedBuffers&&) = delete;
                SharedBuffers& operator=(SharedBuffers&&) = delete;

                /**
                 * @brief Shares a buffer; one already shared keeps its version.
                 * @param handle A live handle.
                 * @return The buffer's wire handle; the null handle as id for the null handle.
                 */
                BufferHandle share(GlobalHandle handle, std::uint64_t size_bytes);

                /**
                 * @brief Stops sharing a buffer and waits for the copies of it in progress.
                 * @return The handle, or the null handle when it was not shared.
                 */
                GlobalHandle unshare(GlobalHandle handle) noexcept;

                /** @brief Returns the current wire handle of a buffer, or nothing. */
                [[nodiscard]] std::optional<BufferHandle> lookup(GlobalHandle handle) const;

                /**
                 * @brief Writes the current wire handle of each buffer into @p out, under one lock.
                 * @param out Cleared first; its capacity is reused.
                 * @return False when a handle is not shared; @p out is then unspecified.
                 */
                [[nodiscard]] bool resolve(SushiRuntime::span<const GlobalHandle> handles,
                                           std::vector<BufferHandle>& out) const;

                /**
                 * @brief Rewrites each wire handle to its buffer's current version, under one lock.
                 * @return False when an id is gone; the handles are then unspecified.
                 */
                [[nodiscard]] bool refresh(SushiRuntime::span<BufferHandle> handles) const;

                /**
                 * @brief Raises the version of each buffer by one and writes it into the wire
                 *        handle, under one lock; an id that is gone is skipped.
                 */
                void bump(SushiRuntime::span<BufferHandle> handles) noexcept;

                /** @brief Raises the version of each buffer in @p handles that is shared. */
                void bump_handles(SushiRuntime::span<const GlobalHandle> handles) noexcept;

                /**
                 * @brief Returns the device whose instance of a buffer a node on @p device works
                 *        on: that device when it holds one, else the buffer's home, as
                 *        KernelPointers::bind() does.
                 * @return Nothing when the handle has no live instance on a device.
                 */
                [[nodiscard]] std::optional<std::size_t> instance_device(GlobalHandle handle,
                                                                         std::size_t device) const;

                /**
                 * @brief Copies bytes out of a buffer.
                 * @param out Its size is the number of bytes wanted; 0 only checks.
                 * @param device The device whose instance is read.
                 * @pre A task in flight reads the buffer, so the bytes it uses have no writer.
                 */
                [[nodiscard]] BufferAccessStatus read(GlobalHandle id, std::uint64_t offset,
                                                      SushiRuntime::span<std::byte> out,
                                                      std::size_t device) const;

                /**
                 * @brief Copies bytes into a buffer; its version does not change.
                 * @param device The device whose instance is written.
                 * @pre A task in flight writes these bytes, so no other node touches them.
                 */
                [[nodiscard]] BufferAccessStatus write(GlobalHandle id, std::uint64_t offset,
                                                       SushiRuntime::span<const std::byte> in,
                                                       std::size_t device);

            private:
                /** @brief Holds one shared buffer and counts the copies in progress on it. */
                struct Entry;

                /** @brief Admits one copy of a buffer and counts it until the copy ends. */
                class Copy;

                /// @brief Tells where the instances of a handle are; outlives the set.
                const HandleHomeReader& handles_;

                /// @brief Copies the bytes of an instance on its device; outlives the set.
                Internal::Memory::HostAccess& access_;

                /// @brief Devices the resolver may hold an instance on.
                std::size_t device_count_;

                /// @brief Guards by_handle_ and every entry in it; free during a copy.
                mutable std::mutex mutex_;

                /// @brief Tells unshare() that a copy ended.
                mutable std::condition_variable copy_ended_;

                /// @brief Entries by the handle that names the buffer.
                std::unordered_map<GlobalHandle, std::unique_ptr<Entry>> by_handle_;
        };

    } // namespace Distributed
} // namespace SushiRuntime
