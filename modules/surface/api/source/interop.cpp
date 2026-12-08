/**************************************************************************/
/* interop.cpp                                                            */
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
 * @file interop.cpp
 * @brief Implements the members of Interop that call the interop functions of the engine.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/interop/README.md
 */

#include <SushiRuntime/api/interop/interop.hpp>

#include <cstddef>
#include <optional>
#include <string>
#include <utility>

#include <SushiRuntime/core/allocation.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/interop/external_memory.hpp>
#include <SushiRuntime/interop/interop_capabilities.hpp>
#include <SushiRuntime/memory_exchange/capability_cache.hpp>
#include <SushiRuntime/memory_exchange/memory_exchange.hpp>
#include <SushiRuntime/memory/usm_allocator.hpp>
#include <SushiRuntime/memory/usm_request.hpp>

namespace SushiRuntime
{
    namespace
    {
        /**
         * @brief Moves an allocation of the engine into the block a Buffer holds.
         * @return The block, or the error allocation holds.
         */
        [[nodiscard]] Result<Detail::MemoryBlock>
        owned_block(Result<Detail::Allocation> allocation)
        {
            if (!allocation)
                return make_error(std::move(allocation.error()));
            return Detail::MemoryBlock{std::move(*allocation)};
        }

        /** @brief Returns the residency of a USM kind. */
        [[nodiscard]] Residency residency_of(Internal::Memory::USMKind kind) noexcept
        {
            switch (kind)
            {
                case Internal::Memory::USMKind::Host:   return Residency::Host;
                case Internal::Memory::USMKind::Shared: return Residency::Shared;
                case Internal::Memory::USMKind::Device: return Residency::Device;
            }
            return Residency::Shared;
        }
    } // namespace

    Result<InteropCapabilities> Interop::capabilities(DeviceIndex device) const
    {
        return Internal::MemoryExchange::query_capabilities(
            Internal::ContextAccess::context(context_),
            Internal::ContextAccess::capability_cache(context_), device.value());
    }

    Result<Detail::MemoryBlock> Interop::export_host_block(std::size_t bytes, DeviceIndex device,
                                                           std::size_t alignment) const
    {
        return owned_block(Internal::MemoryExchange::export_host_memory(
            Internal::ContextAccess::shared(context_), bytes, device.value(), alignment));
    }

    Result<Detail::MemoryBlock>
    Interop::import_device_block(const ExternalMemoryDescriptor& descriptor, std::size_t bytes,
                                 DeviceIndex device) const
    {
        return owned_block(Internal::MemoryExchange::import_device_memory(
            Internal::ContextAccess::shared(context_),
            Internal::ContextAccess::capability_cache(context_), descriptor, bytes,
            device.value()));
    }

    Result<void> Interop::require_stated_residency(const void* address, DeviceIndex device,
                                                   Residency stated) const
    {
        Internal::Execution::RuntimeContext& context = Internal::ContextAccess::context(context_);
        if (device.value() >= context.memory().device_count())
            return {};
        const std::optional<Internal::Memory::USMKind> kind = context.memory().kind_of(address, device.value());
        if (!kind || residency_of(*kind) == stated)
            return {};
        const Residency actual = residency_of(*kind);
#if defined(__ACPP__) || defined(__HIPSYCL__)
        // AdaptiveCpp's host backend names shared USM host USM, so the two cannot be told apart.
        if (actual == Residency::Host && stated == Residency::Shared &&
            context.devices().queue(device.value()).get_device().is_cpu())
            return {};
#endif
        return make_error(Error{
            ErrorCode::InvalidArgument,
            std::string("Interop::borrow: the device knows the memory as Residency::") +
                residency_name(actual) + " USM, but the call states Residency::" +
                residency_name(stated) + "; pass Residency::" + residency_name(actual) + "."});
    }
} // namespace SushiRuntime
