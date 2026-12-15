/**************************************************************************/
/* sample_statistics.cpp                                                  */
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
 * @file sample_statistics.cpp
 * @brief Implements the order statistics of a row's samples.
 * @author Mustafa Garip
 */

#include "sample_statistics.hpp"

#include <algorithm>
#include <cmath>

namespace GraphRuntimes
{
    namespace
    {
        /**
         * @brief Returns the @p fraction percentile of @p sorted by linear interpolation
         *        between the two nearest ranks.
         * @pre @p sorted is ascending and not empty; @p fraction is in [0, 1].
         */
        double percentile(const std::vector<double>& sorted, double fraction) noexcept
        {
            const double rank = fraction * static_cast<double>(sorted.size() - 1);
            const std::size_t below = static_cast<std::size_t>(std::floor(rank));
            const std::size_t above = std::min(below + 1, sorted.size() - 1);
            const double weight = rank - static_cast<double>(below);
            return sorted[below] + (sorted[above] - sorted[below]) * weight;
        }
    } // namespace

    SampleStatistics summarize(std::vector<double> samples)
    {
        SampleStatistics statistics;
        if (samples.empty())
            return statistics;

        std::sort(samples.begin(), samples.end());
        statistics.median = percentile(samples, 0.50);
        statistics.lower_quartile = percentile(samples, 0.25);
        statistics.upper_quartile = percentile(samples, 0.75);
        statistics.p95 = percentile(samples, 0.95);
        statistics.minimum = samples.front();
        statistics.maximum = samples.back();
        statistics.count = samples.size();
        return statistics;
    }
} // namespace GraphRuntimes
