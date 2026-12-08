/**************************************************************************/
/* part_time_buckets.hpp                                                  */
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
 * @file part_time_buckets.hpp
 * @brief Declares PartTimeBuckets, the measured time of each device and kind at size buckets.
 * @see docs/design/GLOBAL_HANDLE/WORK_SHARING.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>
#include <map>
#include <optional>
#include <utility>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/operation_kind.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/machine/link_bandwidth.hpp>
#include <SushiRuntime/partitioning/speed_curve.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /** @brief Holds the weight a new sample moves a bucket by, as the profile fold moves an entry: 0.25. */
        constexpr double K_BUCKET_WEIGHT = K_MEASUREMENT_WEIGHT;

        /**
         * @brief Holds, per device and operation kind, the seconds per operation measured at each size bucket.
         *
         * Bucket b holds the dispatches of 2^b to 2^(b+1) - 1 operations; its point sits at 2^b operations.
         * The first sample sets a bucket and each later one moves it K_BUCKET_WEIGHT of the way. The launch
         * latency of a device is weighted the same way.
         */
        class SUSHIRUNTIME_API PartTimeBuckets final
        {
            public:
                /**
                 * @brief Folds one dispatch of operations that took seconds on device into its bucket.
                 *
                 * A dispatch of no operations or with a time that is not finite and positive is ignored.
                 */
                void record(const PlannedExecutor& device, OperationKind kind, std::uint64_t operations, double seconds);

                /** @brief Folds one launch latency of device, in seconds; one that is not finite and positive is ignored. */
                void record_launch(const PlannedExecutor& device, double seconds);

                /** @brief Returns the curve of device and kind over operations; empty when nothing was measured. */
                [[nodiscard]] SpeedCurve curve(const PlannedExecutor& device, OperationKind kind) const;

                /** @brief Returns the weighted launch latency of device; nothing when none was measured. */
                [[nodiscard]] std::optional<double> launch_seconds(const PlannedExecutor& device) const;

            private:
                /// @brief Seconds per operation by bucket exponent, per device and kind.
                std::map<std::pair<PlannedExecutor, OperationKind>, std::map<std::uint32_t, double>> rates_;

                /// @brief Weighted launch latency per device.
                std::map<PlannedExecutor, double> launches_;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
