/**************************************************************************/
/* part_delivery.cpp                                                      */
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
 * @file part_delivery.cpp
 * @brief Implements deliver_part_records().
 * @see modules/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partition_session/part_delivery.hpp>

#include <cstddef>
#include <cstdint>
#include <optional>

#include <SushiRuntime/core/node_cost.hpp>
#include <SushiRuntime/handle/device_key.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief The seconds in one nanosecond. */
            constexpr double K_SECONDS_PER_NANOSECOND = 1.0e-9;

            /** @brief Returns the pairing of @p device in @p clocks, or nothing when the run paired none. */
            [[nodiscard]] std::optional<ClockPairing> pairing_of(std::uint32_t device,
                                                                 const std::vector<DeviceClock>& clocks)
            {
                for (const DeviceClock& clock : clocks)
                    if (clock.device_index == device)
                        return clock.pairing;
                return std::nullopt;
            }

            /** @brief Returns the seconds from @p record's submit to its start, or nothing when they are not ordered. */
            [[nodiscard]] std::optional<double> launch_seconds_of(const Graph::PartRecord& record,
                                                                  const ClockPairing& pairing)
            {
                const std::int64_t start_steady = static_cast<std::int64_t>(pairing.steady_ns) +
                                                  (static_cast<std::int64_t>(record.start_ns) -
                                                   static_cast<std::int64_t>(pairing.event_ns));
                const std::int64_t launch = start_steady - static_cast<std::int64_t>(record.submit_ns);
                if (launch <= 0)
                    return std::nullopt;
                return static_cast<double>(launch) * K_SECONDS_PER_NANOSECOND;
            }
        } // namespace

        std::vector<DispatchObservation> deliver_part_records(const std::vector<Graph::PartRecord>& records,
                                                              const std::vector<DeviceClock>& clocks,
                                                              const DeviceKeyTable& devices, ProfileStore& store)
        {
            std::vector<DispatchObservation> observations;
            observations.reserve(records.size());
            for (const Graph::PartRecord& record : records)
            {
                if (static_cast<std::size_t>(record.device_index) >= devices.by_index.size())
                    continue;
                const DeviceKey& device = devices.by_index[record.device_index];
                const std::optional<ClockPairing> pairing = pairing_of(record.device_index, clocks);
                const std::optional<double> launch =
                    pairing ? launch_seconds_of(record, *pairing) : std::optional<double>();
                if (launch)
                    store.record_launch(device, *launch);
                if (record.operations == 0 || record.end_ns <= record.start_ns)
                    continue;
                NodeCost cost;
                cost.operations = record.operations;
                cost.kind = record.kind;
                DispatchObservation observation;
                observation.device = device;
                observation.cost = cost;
                observation.seconds = static_cast<double>(record.end_ns - record.start_ns) * K_SECONDS_PER_NANOSECOND;
                observation.is_part = true;
                observations.push_back(observation);
            }
            return observations;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
