/**************************************************************************/
/* device_profile_wire.hpp                                                */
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
 * @file device_profile_wire.hpp
 * @brief Declares reported_profile() and profile_of(), which carry a device's static profile in a HELLO and back.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/device_profile/device_profile.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Returns the part of @p profile a worker reports in HELLO: capacity, reserve, memory bandwidth,
         *        base throughput, every throughput per kind and the power.
         *
         * The copy paths and the host links name the worker's own memory and are not sent.
         */
        [[nodiscard]] SUSHIRUNTIME_API Wire::HelloDeviceProfile reported_profile(const Internal::Coherence::DeviceProfile& profile);

        /**
         * @brief Returns the profile the master prices a worker's device by: the one it reported, or the static
         *        default of the device's kind and memory (default_profile()) when it reported none.
         *
         * A repeated kind keeps its last rate.
         */
        [[nodiscard]] SUSHIRUNTIME_API Internal::Coherence::DeviceProfile
        profile_of(const DeviceFacts& device, const Wire::HelloDeviceProfile& reported);
    } // namespace Distributed
} // namespace SushiRuntime
