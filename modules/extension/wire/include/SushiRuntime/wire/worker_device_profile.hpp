/**************************************************************************/
/* worker_device_profile.hpp                                              */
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
 * @file worker_device_profile.hpp
 * @brief Declares WorkerDeviceProfile, the static speed and size of one device of a worker.
 * @author Mustafa Garip
 * @see modules/extension/wire/README.md
 */

#pragma once

#include <cstdint>
#include <optional>
#include <vector>

namespace SushiRuntime::Distributed::Wire
{
    /** @brief Holds one measured throughput of a worker's device: a kind of work and its rate. */
    struct WorkerThroughput
    {
        std::uint32_t kind = 0;             /**< OperationKind::value of the work. */
        double operations_per_second = 0.0; /**< Rate of that kind; finite and not negative. */

        /** @brief Returns whether both fields are equal. */
        [[nodiscard]] bool operator==(const WorkerThroughput& other) const noexcept
        {
            return kind == other.kind && operations_per_second == other.operations_per_second;
        }
    };

    /**
     * @brief Holds the fields of a device profile file the cost model reads, less the copy
     *        paths, which name the worker's own memory.
     *
     * Every number is finite and not negative. A profile that states nothing leaves the device
     * at the static default of its kind.
     */
    struct WorkerDeviceProfile
    {
        /** @brief Counts the bytes the device's memory pool holds. */
        std::uint64_t capacity_bytes = 0;

        /** @brief Counts the bytes of the pool the runtime leaves free. */
        std::uint64_t reserve_bytes = 0;

        /** @brief Holds the bytes per second in the device's own memory. */
        double memory_bandwidth = 0.0;

        /** @brief Holds the operations per second of a kind with no entry. */
        double base_throughput = 0.0;

        /** @brief Holds the rate of each kind; a repeated kind keeps its last rate. */
        std::vector<WorkerThroughput> throughputs;

        /** @brief Holds the watts the device draws while busy; nothing when unstated. */
        std::optional<double> power_watts;

        /** @brief Returns whether the profile states nothing: no number, no rate and no power. */
        [[nodiscard]] bool is_empty() const noexcept
        {
            return capacity_bytes == 0 && reserve_bytes == 0 && memory_bandwidth == 0.0 &&
                   base_throughput == 0.0 && throughputs.empty() && !power_watts;
        }
    };
} // namespace SushiRuntime::Distributed::Wire
