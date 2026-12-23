/**************************************************************************/
/* fake_instance_memory.hpp                                               */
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
 * @file fake_instance_memory.hpp
 * @brief Declares FakeInstanceMemory, the heap adapter of the ports a device's bytes go through.
 * @see tests/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <cstring>
#include <functional>
#include <iterator>
#include <map>
#include <memory>
#include <optional>
#include <unordered_map>
#include <utility>
#include <vector>

#include <SushiRuntime/coherence/instance_allocator.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/handle/memory_space_id.hpp>
#include <SushiRuntime/memory/host_access.hpp>
#include <SushiRuntime/memory/usm_request.hpp>
#include <SushiRuntime/task/handle_location.hpp>

namespace TestSupport
{
    /**
     * @brief Serves the memory of the host and of devices from the heap, and copies bytes in and
     *        out of it.
     *
     * The address it gives for a device's memory is a decoy: the bytes the device holds are
     * elsewhere, and only read(), write() and bytes_at() reach them. A unit that dereferences such
     * an address works on other bytes, and the test sees it. One thread uses it at a time.
     */
    class FakeInstanceMemory final : public SushiRuntime::Internal::Coherence::InstanceAllocator,
                                     public SushiRuntime::Internal::Memory::HostAccess
    {
        public:
            /**
             * @brief Serves at most @p bytes in a space from here on; an allocation past them
             *        returns null.
             */
            void limit(SushiRuntime::MemorySpaceID space, std::size_t bytes)
            {
                limits_[space] = bytes;
            }

            /** @brief Makes every later copy fail, as a device that is gone does. */
            void refuse_copies() noexcept
            {
                refuses_copies_ = true;
            }

            /** @brief Makes the next copy fail and the ones after it succeed. */
            void refuse_next_copy() noexcept
            {
                refuses_next_copy_ = true;
            }

            /** @brief Calls @p hook once, at the start of the next allocation. */
            void before_next_allocation(std::function<void()> hook)
            {
                before_allocation_ = std::move(hook);
            }

            /** @brief Calls @p hook once, at the start of the next copy. */
            void before_next_copy(std::function<void()> hook)
            {
                before_copy_ = std::move(hook);
            }

            /** @brief Returns the number of copies asked for, the refused ones included. */
            [[nodiscard]] std::size_t copies() const noexcept
            {
                return copies_;
            }

            /** @brief Returns the number of blocks not released yet. */
            [[nodiscard]] std::size_t live_blocks() const noexcept
            {
                return blocks_.size();
            }

            /** @brief Returns the bytes the memory behind an address allocate() returned holds. */
            [[nodiscard]] std::vector<std::byte> bytes_at(const void* address) const
            {
                const Block& block = blocks_.at(static_cast<const std::byte*>(address));
                const std::byte* const held = block.held();
                return std::vector<std::byte>(held, held + block.size_bytes);
            }

            /** @brief Returns the memory space of an address allocate() returned. */
            [[nodiscard]] SushiRuntime::MemorySpaceID space_of(const void* address) const
            {
                return blocks_.at(static_cast<const std::byte*>(address)).space;
            }

            [[nodiscard]] void* allocate(SushiRuntime::MemorySpaceID space, std::size_t bytes,
                                         std::size_t /*alignment*/) override
            {
                run_once(before_allocation_);
                const auto limit = limits_.find(space);
                if (limit != limits_.end() && live_bytes(space) + bytes > limit->second)
                    return nullptr;

                Block block;
                block.space = space;
                block.size_bytes = bytes;
                block.address.reset(new std::byte[bytes]());
                if (space != SushiRuntime::Internal::Graph::host_memory_space())
                    block.device_bytes.reset(new std::byte[bytes]());
                std::byte* const address = block.address.get();
                blocks_.emplace(address, std::move(block));
                return address;
            }

            void release(SushiRuntime::MemorySpaceID /*space*/, void* address) noexcept override
            {
                blocks_.erase(static_cast<const std::byte*>(address));
            }

            [[nodiscard]] std::optional<SushiRuntime::Internal::Memory::USMKind>
            kind_of(SushiRuntime::MemorySpaceID space) const noexcept override
            {
                return space == SushiRuntime::Internal::Graph::host_memory_space()
                           ? SushiRuntime::Internal::Memory::USMKind::Host
                           : SushiRuntime::Internal::Memory::USMKind::Device;
            }

            [[nodiscard]] SushiRuntime::Result<void> read(std::size_t /*device*/, void* destination,
                                                          const void* source,
                                                          std::size_t bytes) noexcept override
            {
                return copy(destination, held_at(source), bytes);
            }

            [[nodiscard]] SushiRuntime::Result<void> write(std::size_t /*device*/,
                                                           void* destination, const void* source,
                                                           std::size_t bytes) noexcept override
            {
                return copy(held_at(destination), source, bytes);
            }

        private:
            /**
             * @brief Holds one allocation: the address given out and, for a device, the bytes it
             *        holds.
             */
            struct Block
            {
                /** @brief The memory space of the allocation. */
                SushiRuntime::MemorySpaceID space;

                /** @brief The size of the allocation. */
                std::size_t size_bytes = 0;

                /** @brief The memory at the address given out. */
                std::unique_ptr<std::byte[]> address;

                /** @brief What a device holds; null for host memory. */
                std::unique_ptr<std::byte[]> device_bytes;

                /** @brief Returns the bytes the allocation really holds. */
                [[nodiscard]] std::byte* held() const noexcept
                {
                    return device_bytes != nullptr ? device_bytes.get() : address.get();
                }
            };

            /** @brief Calls a hook if there is one, and forgets it first. */
            static void run_once(std::function<void()>& hook)
            {
                if (hook)
                    std::exchange(hook, nullptr)();
            }

            /**
             * @brief Returns where the bytes behind an address are; an unknown address is its own.
             */
            [[nodiscard]] std::byte* held_at(const void* address) const
            {
                std::byte* const at = static_cast<std::byte*>(const_cast<void*>(address));
                const auto next = blocks_.upper_bound(at);
                if (next == blocks_.begin())
                    return at;
                const Block& block = std::prev(next)->second;
                const std::ptrdiff_t offset = at - block.address.get();
                const bool is_inside = offset < static_cast<std::ptrdiff_t>(block.size_bytes);
                return is_inside ? block.held() + offset : at;
            }

            /** @brief Copies bytes, or fails when copies are refused. */
            [[nodiscard]] SushiRuntime::Result<void> copy(void* destination, const void* source,
                                                          std::size_t bytes)
            {
                ++copies_;
                run_once(before_copy_);
                if (std::exchange(refuses_next_copy_, false) || refuses_copies_)
                    return SushiRuntime::make_error(SushiRuntime::Error{
                        SushiRuntime::ErrorCode::DeviceLost, "the fake memory refuses copies"});
                if (bytes != 0)
                    std::memcpy(destination, source, bytes);
                return {};
            }

            /** @brief Returns the bytes not released yet in a space. */
            [[nodiscard]] std::size_t live_bytes(SushiRuntime::MemorySpaceID space) const
            {
                std::size_t total = 0;
                for (const auto& block : blocks_)
                    total += block.second.space == space ? block.second.size_bytes : 0;
                return total;
            }

            /// @brief The allocations not released, by the address given out.
            std::map<const std::byte*, Block> blocks_;

            /// @brief The most bytes live at once in a space; a space not named has no limit.
            std::unordered_map<SushiRuntime::MemorySpaceID, std::size_t> limits_;

            /// @brief What the next allocation calls first.
            std::function<void()> before_allocation_;

            /// @brief What the next copy calls first.
            std::function<void()> before_copy_;

            /// @brief The copies asked for.
            std::size_t copies_ = 0;

            /// @brief Whether every copy fails.
            bool refuses_copies_ = false;

            /// @brief Whether the next copy fails.
            bool refuses_next_copy_ = false;
    };
} // namespace TestSupport
