/**************************************************************************/
/* sleep_probe.cpp                                                        */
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
 * @file sleep_probe.cpp
 * @brief Implements median_sleep().
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#include "sleep_probe.hpp"

#include <thread>
#include <utility>
#include <vector>

#include "sample_statistics.hpp"

namespace GraphRuntimes
{
    double median_sleep(std::chrono::microseconds request, std::size_t count)
    {
        std::vector<double> lengths;
        lengths.reserve(count);
        for (std::size_t i = 0; i < count; ++i)
        {
            const auto start = std::chrono::steady_clock::now();
            std::this_thread::sleep_for(request);
            const auto end = std::chrono::steady_clock::now();
            lengths.push_back(std::chrono::duration<double, std::micro>(end - start).count());
        }
        return summarize(std::move(lengths)).median;
    }
} // namespace GraphRuntimes
