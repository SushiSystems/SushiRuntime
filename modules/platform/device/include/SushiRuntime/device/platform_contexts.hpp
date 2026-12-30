/**************************************************************************/
/* platform_contexts.hpp                                                  */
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
 * @file platform_contexts.hpp
 * @brief Declares PlatformContexts, the SYCL contexts of a device list, one per platform.
 * @author Mustafa Garip
 * @see modules/platform/device/README.md
 */

#pragma once

#include <cstddef>
#include <deque>
#include <mutex>
#include <optional>
#include <vector>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Device
    {
        /**
         * @brief Holds one SYCL context per platform of a device list, each made on first use.
         *
         * No other object of the process shares these contexts.
         * @see modules/platform/device/README.md
         */
        class SUSHIRUNTIME_API PlatformContexts final
        {
            public:
                /** @param devices Device i is entry i. */
                explicit PlatformContexts(const std::vector<sycl::device>& devices);

                PlatformContexts(const PlatformContexts&) = delete;
                PlatformContexts& operator=(const PlatformContexts&) = delete;
                PlatformContexts(PlatformContexts&&) = delete;
                PlatformContexts& operator=(PlatformContexts&&) = delete;
                ~PlatformContexts() = default;

                /**
                 * @brief Returns the context a device shares with the listed devices of its platform.
                 * @pre device is a position of the list.
                 */
                [[nodiscard]] const sycl::context& context_of(std::size_t device);

            private:
                /** @brief Holds the listed devices of one platform and their context. */
                struct Platform
                {
                    std::vector<sycl::device> devices;    /**< Every listed device of the platform. */
                    std::once_flag once;                  /**< Guards the making of the context. */
                    std::optional<sycl::context> context; /**< Empty until its first use. */
                };

                /** @brief Entry i is the position in platforms_ of device i's platform. */
                std::vector<std::size_t> platform_of_;

                /** @brief The platforms; a deque, since a once_flag does not move. */
                std::deque<Platform> platforms_;
        };
    } // namespace Internal::Device
} // namespace SushiRuntime
