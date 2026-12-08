/**************************************************************************/
/* speed_curve.cpp                                                        */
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
 * @file speed_curve.cpp
 * @brief Implements SpeedCurve.
 * @see docs/design/GLOBAL_HANDLE/WORK_SHARING.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/speed_curve.hpp>

#include <algorithm>
#include <cmath>

#include <SushiRuntime/core/assert.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        SpeedCurve SpeedCurve::constant(double seconds_per_unit)
        {
            SpeedCurve curve;
            curve.set_point(1.0, seconds_per_unit);
            return curve;
        }

        void SpeedCurve::set_point(double units, double seconds)
        {
            SR_VERIFY(units > 0.0 && std::isfinite(units), "SpeedCurve::set_point(): the size must be positive.");
            SR_VERIFY(seconds >= 0.0 && std::isfinite(seconds),
                      "SpeedCurve::set_point(): the seconds must be finite and not negative.");
            const auto at = std::lower_bound(points_.begin(), points_.end(), units,
                                             [](const SpeedPoint& point, double size) { return point.units < size; });
            if (at != points_.end() && at->units == units)
                at->seconds = seconds;
            else
                points_.insert(at, SpeedPoint{units, seconds});
        }

        double SpeedCurve::seconds(double units) const
        {
            SR_VERIFY(!points_.empty(), "SpeedCurve::seconds(): the curve holds no point; check is_empty().");
            if (units <= 0.0)
                return 0.0;
            const SpeedPoint& first = points_.front();
            if (units <= first.units)
                return units * first.seconds / first.units;
            const SpeedPoint& last = points_.back();
            if (units >= last.units)
                return units * last.seconds / last.units;
            const auto upper = std::lower_bound(points_.begin(), points_.end(), units,
                                                [](const SpeedPoint& point, double size) { return point.units < size; });
            const SpeedPoint& high = *upper;
            const SpeedPoint& low = *(upper - 1);
            const double along = (units - low.units) / (high.units - low.units);
            return low.seconds + along * (high.seconds - low.seconds);
        }

        SpeedCurve SpeedCurve::scaled(double factor) const
        {
            SR_VERIFY(factor > 0.0 && std::isfinite(factor), "SpeedCurve::scaled(): the factor must be positive.");
            SpeedCurve curve;
            curve.points_.reserve(points_.size());
            for (const SpeedPoint& point : points_)
                curve.points_.push_back(SpeedPoint{point.units / factor, point.seconds});
            return curve;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
