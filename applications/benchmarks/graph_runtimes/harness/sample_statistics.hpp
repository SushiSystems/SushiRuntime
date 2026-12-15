/**************************************************************************/
/* sample_statistics.hpp                                                  */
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
 * @file sample_statistics.hpp
 * @brief Declares the order statistics a row of the comparison reports over its samples.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <vector>

namespace GraphRuntimes
{
    /** @brief Holds the order statistics of one row's samples, in the row's unit. */
    struct SampleStatistics
    {
        double median = 0.0;        /**< The 50th percentile. */
        double lower_quartile = 0.0; /**< The 25th percentile. */
        double upper_quartile = 0.0; /**< The 75th percentile. */
        double p95 = 0.0;           /**< The 95th percentile. */
        double minimum = 0.0;       /**< The smallest sample. */
        double maximum = 0.0;       /**< The largest sample. */
        std::size_t count = 0;      /**< The number of samples. */
    };

    /**
     * @brief Summarises @p samples with linearly interpolated percentiles.
     * @return Every field zero when @p samples is empty.
     */
    [[nodiscard]] SampleStatistics summarize(std::vector<double> samples);
} // namespace GraphRuntimes
