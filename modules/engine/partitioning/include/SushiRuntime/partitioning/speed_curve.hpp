/**************************************************************************/
/* speed_curve.hpp                                                        */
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
 * @file speed_curve.hpp
 * @brief Declares SpeedCurve, the seconds an executor takes as a function of the size of its work.
 * @see docs/design/GLOBAL_HANDLE/WORK_SHARING.md
 * @author Mustafa Garip
 */

#pragma once

#include <vector>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /** @brief Holds one measured size of a SpeedCurve and the seconds it took. */
        struct SpeedPoint
        {
            double units = 0.0;   /**< Size of the work, positive. */
            double seconds = 0.0; /**< Seconds the work of that size took, not negative. */

            /** @brief Returns whether both fields are equal. */
            [[nodiscard]] bool operator==(const SpeedPoint& other) const noexcept
            {
                return units == other.units && seconds == other.seconds;
            }
        };

        /**
         * @brief Gives the seconds a work of any size takes from the sizes measured.
         *
         * Between two measured sizes the time is interpolated linearly. Below the smallest and above
         * the largest, the time is the size times the rate of that nearest point.
         */
        class SUSHIRUNTIME_API SpeedCurve final
        {
            public:
                /** @brief Builds a curve with no point; seconds() may not be asked of it. */
                SpeedCurve() = default;

                /** @brief Returns the curve of a constant rate: seconds_per_unit for every unit. */
                [[nodiscard]] static SpeedCurve constant(double seconds_per_unit);

                /**
                 * @brief Stores seconds as the time of units, in place of a point of the same size.
                 * @pre units is positive and seconds is finite and not negative.
                 */
                void set_point(double units, double seconds);

                /** @brief Returns whether the curve holds no point. */
                [[nodiscard]] bool is_empty() const noexcept
                {
                    return points_.empty();
                }

                /**
                 * @brief Returns the seconds a work of units takes; zero for no units.
                 * @pre is_empty() is false.
                 */
                [[nodiscard]] double seconds(double units) const;

                /** @brief Returns the curve over a unit that holds factor units of this curve. */
                [[nodiscard]] SpeedCurve scaled(double factor) const;

                /** @brief Returns the points in ascending size. */
                [[nodiscard]] const std::vector<SpeedPoint>& points() const noexcept
                {
                    return points_;
                }

            private:
                /// @brief The measured sizes, ascending, no two equal.
                std::vector<SpeedPoint> points_;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
