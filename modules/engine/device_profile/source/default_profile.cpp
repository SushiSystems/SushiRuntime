/**************************************************************************/
/* default_profile.cpp                                                    */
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
 * @file default_profile.cpp
 * @brief Defines default_profile(), the static profile of a device that states none, by its kind.
 * @see modules/engine/device_profile/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/device_profile/default_profile.hpp>

#include <array>
#include <cstddef>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief Holds the operations per second and the memory bytes per second of one kind of device. */
            struct KindRates
            {
                double operations_per_second = 0.0;   /**< Base throughput. */
                double memory_bytes_per_second = 0.0; /**< Memory bandwidth. */
            };

            /** @brief Holds the rates of each kind, indexed by its value: CPU, GPU, accelerator, other. */
            constexpr std::array<KindRates, 4> K_KIND_RATES = {
                KindRates{1.0e10, 2.0e10}, KindRates{1.0e12, 5.0e11}, KindRates{1.0e11, 1.0e11},
                KindRates{1.0e9, 1.0e10}};
        } // namespace

        DeviceProfile default_profile(DeviceKind kind, std::uint64_t memory_bytes)
        {
            const std::size_t index = static_cast<std::size_t>(kind);
            const KindRates rates = K_KIND_RATES[index < K_KIND_RATES.size() ? index : K_KIND_RATES.size() - 1];
            DeviceProfile profile;
            profile.capacity_bytes = memory_bytes;
            profile.base_throughput = rates.operations_per_second;
            profile.memory_bandwidth = rates.memory_bytes_per_second;
            return profile;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
