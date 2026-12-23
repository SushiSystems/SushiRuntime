/**************************************************************************/
/* usm_host_access.hpp                                                    */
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
 * @file usm_host_access.hpp
 * @brief Declares USMHostAccess, the HostAccess over the runtime's USM allocator.
 * @author Mustafa Garip
 * @see modules/platform/memory/README.md
 */

#pragma once

#include <cstddef>
#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/memory/host_access.hpp>
#include <SushiRuntime/memory/usm_allocator.hpp>

namespace SushiRuntime
{
    namespace Internal::Memory
    {
        /**
         * @brief Copies Shared and Device USM on its device, and every other address on the calling
         *        thread.
         *
         * The calling thread never dereferences Shared or Device USM.
         */
        class SUSHIRUNTIME_API USMHostAccess final : public HostAccess
        {
            public:
                /** @brief Builds the port over @p allocator, which it co-owns; not null. */
                explicit USMHostAccess(std::shared_ptr<USMAllocator> allocator);

                [[nodiscard]] Result<void> read(std::size_t device, void* destination,
                                                const void* source,
                                                std::size_t bytes) noexcept override;

                [[nodiscard]] Result<void> write(std::size_t device, void* destination,
                                                 const void* source,
                                                 std::size_t bytes) noexcept override;

            private:
                /**
                 * @brief Copies on the device when @p allocation is Shared or Device USM, else
                 *        here.
                 */
                [[nodiscard]] Result<void> copy(std::size_t device, const void* allocation,
                                                void* destination, const void* source,
                                                std::size_t bytes) noexcept;

                /// @brief Answers an address's kind and copies on its device.
                std::shared_ptr<USMAllocator> allocator_;
        };
    } // namespace Internal::Memory
} // namespace SushiRuntime
