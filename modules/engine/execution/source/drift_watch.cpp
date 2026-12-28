/**************************************************************************/
/* drift_watch.cpp                                                        */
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
 * @file drift_watch.cpp
 * @brief Implements DriftWatch, which says when a race's winner has changed speed since it won.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/LANE_RACE.md
 */

#include <SushiRuntime/execution/drift_watch.hpp>

#include <algorithm>
#include <cstddef>
#include <cstdint>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        void DriftWatch::begin(std::uint64_t winning_ns, bool is_same_winner)
        {
            winning_ns_ = winning_ns;
            interval_ =
                is_same_winner ? std::min(interval_ * 2, K_LONGEST_INTERVAL) : K_FIRST_INTERVAL;
            samples_.clear();
        }

        bool DriftWatch::has_drifted_at(std::uint64_t submission_ns)
        {
            samples_.push_back(submission_ns);
            if (samples_.size() < K_SAMPLES)
                return false;
            const auto middle = samples_.begin() + static_cast<std::ptrdiff_t>(K_SAMPLES / 2);
            std::nth_element(samples_.begin(), middle, samples_.end());
            const double now_ns = static_cast<double>(*middle);
            const double won_ns = static_cast<double>(winning_ns_);
            samples_.clear();
            return now_ns > won_ns * K_DRIFT_RATIO || now_ns * K_DRIFT_RATIO < won_ns;
        }

    } // namespace Internal::Execution
} // namespace SushiRuntime
