/**************************************************************************/
/* platform_contexts.cpp                                                  */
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
 * @file platform_contexts.cpp
 * @brief Defines PlatformContexts.
 * @author Mustafa Garip
 * @see modules/platform/device/README.md
 */

#include <SushiRuntime/device/platform_contexts.hpp>

#include <SushiRuntime/device/equal_groups.hpp>

namespace SushiRuntime
{
    namespace Internal::Device
    {
        namespace
        {
            /** @brief Returns the platform of every device, in the order of the devices. */
            std::vector<sycl::platform> platforms_of(const std::vector<sycl::device>& devices)
            {
                std::vector<sycl::platform> platforms;
                platforms.reserve(devices.size());
                for (const sycl::device& device : devices)
                    platforms.push_back(device.get_platform());
                return platforms;
            }
        } // namespace

        PlatformContexts::PlatformContexts(const std::vector<sycl::device>& devices)
            : platform_of_(number_equal_groups(platforms_of(devices)))
        {
            for (std::size_t device = 0; device < devices.size(); ++device)
            {
                if (platform_of_[device] == platforms_.size())
                    platforms_.emplace_back();
                platforms_[platform_of_[device]].devices.push_back(devices[device]);
            }
        }

        const sycl::context& PlatformContexts::context_of(std::size_t device)
        {
            Platform& platform = platforms_[platform_of_.at(device)];
            std::call_once(platform.once,
                           [&platform]() { platform.context.emplace(platform.devices); });
            return *platform.context;
        }
    } // namespace Internal::Device
} // namespace SushiRuntime
