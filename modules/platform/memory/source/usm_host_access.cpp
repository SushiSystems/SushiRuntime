/**************************************************************************/
/* usm_host_access.cpp                                                    */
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
 * @file usm_host_access.cpp
 * @brief Implements USMHostAccess: the kind of an allocation decides who copies its bytes.
 * @author Mustafa Garip
 * @see modules/platform/memory/README.md
 */

#include <SushiRuntime/memory/usm_host_access.hpp>

#include <cstring>
#include <optional>
#include <utility>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/error_translation.hpp>
#include <SushiRuntime/memory/usm_request.hpp>

namespace SushiRuntime
{
    namespace Internal::Memory
    {
        USMHostAccess::USMHostAccess(std::shared_ptr<USMAllocator> allocator)
            : allocator_(std::move(allocator))
        {
            SR_VERIFY(allocator_ != nullptr, "USMHostAccess: pass a USM allocator, not null.");
        }

        Result<void> USMHostAccess::read(std::size_t device, void* destination, const void* source,
                                         std::size_t bytes) noexcept
        {
            return copy(device, source, destination, source, bytes);
        }

        Result<void> USMHostAccess::write(std::size_t device, void* destination, const void* source,
                                          std::size_t bytes) noexcept
        {
            return copy(device, destination, destination, source, bytes);
        }

        Result<void> USMHostAccess::copy(std::size_t device, const void* allocation,
                                         void* destination, const void* source,
                                         std::size_t bytes) noexcept
        {
            if (bytes == 0)
                return {};
            return Detail::translate_exceptions(
                [&]()
                {
                    const std::optional<USMKind> kind = allocator_->kind_of(allocation, device);
                    if (kind.has_value() && *kind != USMKind::Host)
                        allocator_->copy(device, destination, source, bytes);
                    else
                        std::memcpy(destination, source, bytes);
                });
        }
    } // namespace Internal::Memory
} // namespace SushiRuntime
