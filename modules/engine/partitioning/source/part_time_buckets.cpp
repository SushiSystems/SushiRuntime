/**************************************************************************/
/* part_time_buckets.cpp                                                  */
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
 * @file part_time_buckets.cpp
 * @brief Implements PartTimeBuckets.
 * @see docs/design/GLOBAL_HANDLE/WORK_SHARING.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/part_time_buckets.hpp>

#include <cmath>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief Returns the exponent of the largest power of two not above operations; operations is positive. */
            [[nodiscard]] std::uint32_t bucket_of(std::uint64_t operations) noexcept
            {
                std::uint32_t exponent = 0;
                while ((operations >>= 1) != 0)
                    ++exponent;
                return exponent;
            }

            /** @brief Moves weighted toward sample by K_BUCKET_WEIGHT, or sets it on the first sample. */
            void weigh(std::optional<double> current, double sample, double& into) noexcept
            {
                into = current ? *current + K_BUCKET_WEIGHT * (sample - *current) : sample;
            }

            /** @brief Returns whether seconds is a time a fold may take. */
            [[nodiscard]] bool is_usable(double seconds) noexcept
            {
                return std::isfinite(seconds) && seconds > 0.0;
            }
        } // namespace

        void PartTimeBuckets::record(const PlannedExecutor& device, OperationKind kind, std::uint64_t operations,
                                     double seconds)
        {
            if (operations == 0 || !is_usable(seconds))
                return;
            std::map<std::uint32_t, double>& buckets = rates_[{device, kind}];
            const std::uint32_t bucket = bucket_of(operations);
            const auto found = buckets.find(bucket);
            const std::optional<double> current =
                found == buckets.end() ? std::nullopt : std::optional<double>(found->second);
            weigh(current, seconds / static_cast<double>(operations), buckets[bucket]);
        }

        void PartTimeBuckets::record_launch(const PlannedExecutor& device, double seconds)
        {
            if (!is_usable(seconds))
                return;
            const auto found = launches_.find(device);
            const std::optional<double> current =
                found == launches_.end() ? std::nullopt : std::optional<double>(found->second);
            weigh(current, seconds, launches_[device]);
        }

        SpeedCurve PartTimeBuckets::curve(const PlannedExecutor& device, OperationKind kind) const
        {
            SpeedCurve curve;
            const auto found = rates_.find({device, kind});
            if (found == rates_.end())
                return curve;
            for (const auto& [bucket, rate] : found->second)
            {
                const double operations = std::ldexp(1.0, static_cast<int>(bucket));
                curve.set_point(operations, operations * rate);
            }
            return curve;
        }

        std::optional<double> PartTimeBuckets::launch_seconds(const PlannedExecutor& device) const
        {
            const auto found = launches_.find(device);
            if (found == launches_.end())
                return std::nullopt;
            return found->second;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
