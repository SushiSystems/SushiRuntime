/**************************************************************************/
/* executor_link.cpp                                                      */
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
 * @file executor_link.cpp
 * @brief Defines MeasuredLink.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/executor_link.hpp>

#include <cmath>
#include <limits>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        MeasuredLink::MeasuredLink(double latency_seconds, double bytes_per_second) noexcept
            : latency_seconds_(latency_seconds), bytes_per_second_(bytes_per_second)
        {

        }

        double MeasuredLink::transfer_seconds(std::uint64_t bytes) const
        {
            if (bytes == 0)
                return 0.0;
            if (!(bytes_per_second_ > 0.0))
                return std::numeric_limits<double>::infinity();
            return latency_seconds_ + static_cast<double>(bytes) / bytes_per_second_;
        }

    } // namespace Internal::Coherence
} // namespace SushiRuntime
