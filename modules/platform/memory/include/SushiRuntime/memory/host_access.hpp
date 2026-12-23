/**************************************************************************/
/* host_access.hpp                                                        */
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
 * @file host_access.hpp
 * @brief Declares HostAccess, the port through which a host thread copies an allocation's bytes.
 * @author Mustafa Garip
 * @see modules/platform/memory/README.md
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/core/result.hpp>

namespace SushiRuntime
{
    namespace Internal::Memory
    {
        /**
         * @brief Copies bytes between host memory and an allocation of a device, whatever its kind.
         *
         * A call returns when the bytes have arrived. Any thread may call it while kernels run on
         * the device, as long as no kernel uses the bytes copied.
         * @see modules/platform/memory/README.md
         */
        class HostAccess
        {
            public:
                virtual ~HostAccess() = default;

                /**
                 * @brief Copies bytes of an allocation into host memory.
                 * @param device The device the allocation belongs to.
                 * @param source Any address inside the allocation; @p bytes from it are inside too.
                 * @return Nothing, or why the copy failed; @p destination is then unspecified.
                 */
                [[nodiscard]] virtual Result<void> read(std::size_t device, void* destination,
                                                        const void* source,
                                                        std::size_t bytes) noexcept = 0;

                /**
                 * @brief Copies bytes of host memory into an allocation.
                 * @param device The device the allocation belongs to.
                 * @param destination Any address inside the allocation; @p bytes from it are inside
                 *         too.
                 * @return Nothing, or why the copy failed; the bytes at @p destination are then
                 *         unspecified.
                 */
                [[nodiscard]] virtual Result<void> write(std::size_t device, void* destination,
                                                         const void* source,
                                                         std::size_t bytes) noexcept = 0;

            protected:
                HostAccess() = default;
                HostAccess(const HostAccess&) = default;
                HostAccess& operator=(const HostAccess&) = default;
                HostAccess(HostAccess&&) = default;
                HostAccess& operator=(HostAccess&&) = default;
        };
    } // namespace Internal::Memory
} // namespace SushiRuntime
