/**************************************************************************/
/* part_delivery.hpp                                                      */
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
 * @file part_delivery.hpp
 * @brief Declares deliver_part_records(), which hands what a run's parts measured to a ProfileStore.
 * @see modules/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/device_profile/dispatch_observation.hpp>
#include <SushiRuntime/partition_session/profile_store.hpp>
#include <SushiRuntime/report/clock_pairing.hpp>
#include <SushiRuntime/task/part_record.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /**
         * @brief Folds each part's launch latency into @p store and returns one observation per part, in record order.
         *
         * A part's launch latency is its start, converted to the steady clock by the DeviceClock of its device in
         * @p clocks, less its submit; a part whose device has no clock gives no latency. A record is dropped from the
         * observations when its device has no key in @p devices, it counts no operations, or its end does not follow
         * its start. Each observation has is_part set and the part's cost.
         */
        [[nodiscard]] SUSHIRUNTIME_API std::vector<DispatchObservation>
        deliver_part_records(const std::vector<Graph::PartRecord>& records, const std::vector<DeviceClock>& clocks,
                             const DeviceKeyTable& devices, ProfileStore& store);
    } // namespace Internal::Coherence
} // namespace SushiRuntime
