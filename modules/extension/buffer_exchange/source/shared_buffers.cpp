/**************************************************************************/
/* shared_buffers.cpp                                                     */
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
 * @file shared_buffers.cpp
 * @brief Implements SharedBuffers.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

#include <utility>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/handle/handle_home_reader.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/memory/host_access.hpp>
#include <SushiRuntime/task/handle_location.hpp>

#include <SushiRuntime/buffer_exchange/buffer_exchange_log_category.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds one shared buffer: its current wire handle and the copies in progress on it.
         */
        struct SharedBuffers::Entry
        {
            BufferHandle wire;      /**< Handle, current version and size. */
            std::size_t copies = 0; /**< Copies of the buffer in progress. */
        };

        namespace
        {
            /** @brief Returns whether @p length bytes at @p offset lie inside @p size bytes. */
            [[nodiscard]] bool lies_inside(std::uint64_t size, std::uint64_t offset,
                                           std::size_t length) noexcept
            {
                return offset <= size && length <= size - offset;
            }

            /** @brief Names the bytes of one copy, for the record of a failed one. */
            struct CopiedBytes
            {
                GlobalHandle id;          /**< The buffer. */
                std::uint64_t offset = 0; /**< The first byte. */
                std::size_t length = 0;   /**< How many bytes. */
                std::size_t device = 0;   /**< The device of the instance. */
            };

            /** @brief Logs a copy the device refused; @p action says which way the bytes went. */
            void log_failed_copy(const char* action, const CopiedBytes& bytes,
                                 const Error& error) noexcept
            {
                SR_LOG_WARN(
                    K_BUFFER_EXCHANGE_LOG_CATEGORY,
                    "{} bytes [{}, {}) of buffer {} on device {} failed: {}; the transfer ends "
                    "and its task does not complete on the worker",
                    action, bytes.offset, bytes.offset + bytes.length, bytes.id.to_low_word(),
                    bytes.device, error.message);
            }
        } // namespace

        /**
         * @brief Admits one copy of a buffer, finds the instance, and counts the copy as in
         *        progress until this object is destroyed.
         */
        class SharedBuffers::Copy final
        {
            public:
                /** @brief Admits a copy of @p length bytes, or records why there is none. */
                Copy(const SharedBuffers& buffers, GlobalHandle id, std::uint64_t offset,
                     std::size_t length, std::size_t device)
                    : buffers_(buffers)
                {
                    const std::lock_guard<std::mutex> lock(buffers_.mutex_);

                    const auto known = buffers_.by_handle_.find(id);
                    if (known == buffers_.by_handle_.end())
                        return;

                    status_ = lies_inside(known->second->wire.size_bytes, offset, length)
                                  ? BufferAccessStatus::Ok
                                  : BufferAccessStatus::OutOfRange;
                    if (status_ != BufferAccessStatus::Ok || length == 0)
                        return;

                    void* const base =
                        device < buffers_.device_count_
                            ? Internal::Graph::resolve_on_device(buffers_.handles_, id, device)
                            : nullptr;
                    if (base == nullptr)
                    {
                        status_ = BufferAccessStatus::Gone;
                        return;
                    }

                    entry_ = known->second.get();
                    ++entry_->copies;
                    address_ = static_cast<std::byte*>(base) + offset;
                }

                /** @brief Ends the copy and wakes an unshare() that waits for it. */
                ~Copy()
                {
                    if (entry_ == nullptr)
                        return;
                    const std::lock_guard<std::mutex> lock(buffers_.mutex_);
                    if (--entry_->copies == 0)
                        buffers_.copy_ended_.notify_all();
                }

                Copy(const Copy&) = delete;
                Copy& operator=(const Copy&) = delete;
                Copy(Copy&&) = delete;
                Copy& operator=(Copy&&) = delete;

                /** @brief Returns the first byte to copy, or null when there is nothing to copy. */
                [[nodiscard]] std::byte* address() const noexcept
                {
                    return address_;
                }

                /**
                 * @brief Returns Ok for an admitted copy or one of no bytes, else why it is
                 *        refused.
                 */
                [[nodiscard]] BufferAccessStatus status() const noexcept
                {
                    return status_;
                }

            private:
                /// @brief The set the buffer belongs to.
                const SharedBuffers& buffers_;

                /// @brief The entry the copy is counted on; null when nothing is copied.
                Entry* entry_ = nullptr;

                /// @brief The first byte to copy; null when nothing is copied.
                std::byte* address_ = nullptr;

                /// @brief Whether the copy was admitted.
                BufferAccessStatus status_ = BufferAccessStatus::Gone;
        };

        SharedBuffers::SharedBuffers(const HandleHomeReader& handles,
                                     Internal::Memory::HostAccess& access,
                                     std::size_t device_count) noexcept
            : handles_(handles), access_(access), device_count_(device_count)
        {

        }

        SharedBuffers::~SharedBuffers() = default;

        BufferHandle SharedBuffers::share(GlobalHandle handle, std::uint64_t size_bytes)
        {
            if (handle.is_null())
                return BufferHandle{};

            std::lock_guard<std::mutex> lock(mutex_);

            const auto known = by_handle_.find(handle);
            if (known != by_handle_.end())
                return known->second->wire;

            auto entry = std::make_unique<Entry>();
            entry->wire.id = handle;
            entry->wire.version = 1;
            entry->wire.size_bytes = size_bytes;
            const BufferHandle shared = entry->wire;
            by_handle_.emplace(handle, std::move(entry));
            return shared;
        }

        GlobalHandle SharedBuffers::unshare(GlobalHandle handle) noexcept
        {
            std::unique_lock<std::mutex> lock(mutex_);

            const auto known = by_handle_.find(handle);
            if (known == by_handle_.end())
                return GlobalHandle::null();

            // Out of the map first, so no copy starts while the ones in progress end.
            const std::unique_ptr<Entry> leaving = std::move(known->second);
            by_handle_.erase(known);
            copy_ended_.wait(lock, [&leaving]
            {
                return leaving->copies == 0;
            });
            return handle;
        }

        std::optional<BufferHandle> SharedBuffers::lookup(GlobalHandle handle) const
        {
            std::lock_guard<std::mutex> lock(mutex_);

            const auto known = by_handle_.find(handle);
            if (known == by_handle_.end())
                return std::nullopt;

            return known->second->wire;
        }

        bool SharedBuffers::resolve(SushiRuntime::span<const GlobalHandle> handles,
                                    std::vector<BufferHandle>& out) const
        {
            out.clear();
            out.reserve(handles.size());

            std::lock_guard<std::mutex> lock(mutex_);
            for (const GlobalHandle handle : handles)
            {
                const auto known = by_handle_.find(handle);
                if (known == by_handle_.end())
                    return false;

                out.push_back(known->second->wire);
            }
            return true;
        }

        bool SharedBuffers::refresh(SushiRuntime::span<BufferHandle> handles) const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (BufferHandle& handle : handles)
            {
                const auto entry = by_handle_.find(handle.id);
                if (entry == by_handle_.end())
                    return false;

                handle.version = entry->second->wire.version;
            }
            return true;
        }

        void SharedBuffers::bump(SushiRuntime::span<BufferHandle> handles) noexcept
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (BufferHandle& handle : handles)
            {
                const auto entry = by_handle_.find(handle.id);
                if (entry == by_handle_.end())
                    continue;

                handle.version = ++entry->second->wire.version;
            }
        }

        void SharedBuffers::bump_handles(SushiRuntime::span<const GlobalHandle> handles) noexcept
        {
            std::lock_guard<std::mutex> lock(mutex_);
            for (const GlobalHandle handle : handles)
            {
                const auto known = by_handle_.find(handle);
                if (known == by_handle_.end())
                    continue;

                ++known->second->wire.version;
            }
        }

        std::optional<std::size_t> SharedBuffers::instance_device(GlobalHandle handle,
                                                                  std::size_t device) const
        {
            if (device < device_count_ &&
                Internal::Graph::resolve_on_device(handles_, handle, device) != nullptr)
                return device;
            return Internal::Graph::home_device_of(handles_, handle, device_count_);
        }

        BufferAccessStatus SharedBuffers::read(GlobalHandle id, std::uint64_t offset,
                                               SushiRuntime::span<std::byte> out,
                                               std::size_t device) const
        {
            const Copy copy(*this, id, offset, out.size(), device);
            if (copy.address() == nullptr)
                return copy.status();

            const Result<void> done = access_.read(device, out.data(), copy.address(), out.size());
            if (done)
                return BufferAccessStatus::Ok;

            log_failed_copy("reading", CopiedBytes{id, offset, out.size(), device}, done.error());
            return BufferAccessStatus::Failed;
        }

        BufferAccessStatus SharedBuffers::write(GlobalHandle id, std::uint64_t offset,
                                                SushiRuntime::span<const std::byte> in,
                                                std::size_t device)
        {
            const Copy copy(*this, id, offset, in.size(), device);
            if (copy.address() == nullptr)
                return copy.status();

            const Result<void> done = access_.write(device, copy.address(), in.data(), in.size());
            if (done)
                return BufferAccessStatus::Ok;

            log_failed_copy("writing", CopiedBytes{id, offset, in.size(), device}, done.error());
            return BufferAccessStatus::Failed;
        }

    } // namespace Distributed
} // namespace SushiRuntime
