/**************************************************************************/
/* static_part_times.cpp                                                  */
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
 * @file static_part_times.cpp
 * @brief Defines static_curve() and StaticPartTimes.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/static_part_times.hpp>

#include <cmath>
#include <utility>

#include <SushiRuntime/core/assert.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        SpeedCurve static_curve(const CostModel& costs, const PlannedExecutor& device, OperationKind kind)
        {
            // The cost model holds the profiles of this machine's devices alone.
            const LocalDevice* local = device.local();
            const DeviceProfile* profile = local != nullptr ? costs.profile(local->device) : nullptr;
            if (profile == nullptr)
                return SpeedCurve();
            return static_curve(*profile, kind);
        }

        SpeedCurve static_curve(const DeviceProfile& profile, OperationKind kind)
        {
            const double throughput = profile.throughput_for(kind);
            if (!(throughput > 0.0) || !std::isfinite(throughput))
                return SpeedCurve();
            return SpeedCurve::constant(1.0 / throughput);
        }

        StaticPartTimes::StaticPartTimes(std::shared_ptr<const CostModel> costs) : costs_(std::move(costs))
        {
            SR_VERIFY(costs_ != nullptr, "StaticPartTimes: pass a cost model, not null.");
        }

        SpeedCurve StaticPartTimes::curve(const PlannedExecutor& device, OperationKind kind) const
        {
            return static_curve(*costs_, device, kind);
        }

        double StaticPartTimes::launch_seconds(const PlannedExecutor& /*device*/) const
        {
            return 0.0;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
