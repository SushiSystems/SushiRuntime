/**************************************************************************/
/* static_part_times.hpp                                                  */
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
 * @file static_part_times.hpp
 * @brief Declares static_curve() and StaticPartTimes, which price a part from a device's static profile alone.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/operation_kind.hpp>
#include <SushiRuntime/device_profile/cost_model.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/partitioning/part_time_source.hpp>
#include <SushiRuntime/partitioning/speed_curve.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /**
         * @brief Returns the constant rate of the static profile of device for kind, seconds by operations.
         * @return An empty curve when device has no profile or a throughput for kind that is not finite and positive.
         */
        [[nodiscard]] SUSHIRUNTIME_API SpeedCurve static_curve(const CostModel& costs, const PlannedExecutor& device,
                                                               OperationKind kind);

        /**
         * @brief Returns the constant rate of @p profile for kind, seconds by operations.
         * @return An empty curve when the throughput for kind is not finite and positive.
         */
        [[nodiscard]] SUSHIRUNTIME_API SpeedCurve static_curve(const DeviceProfile& profile, OperationKind kind);

        /** @brief Gives each executor the static profile's constant rate and no launch latency. */
        class SUSHIRUNTIME_API StaticPartTimes final : public PartTimeSource
        {
            public:
                /** @brief Builds the source over costs, which must not be null. */
                explicit StaticPartTimes(std::shared_ptr<const CostModel> costs);

                [[nodiscard]] SpeedCurve curve(const PlannedExecutor& device, OperationKind kind) const override;

                [[nodiscard]] double launch_seconds(const PlannedExecutor& device) const override;

            private:
                /// @brief The frozen cost model.
                std::shared_ptr<const CostModel> costs_;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
