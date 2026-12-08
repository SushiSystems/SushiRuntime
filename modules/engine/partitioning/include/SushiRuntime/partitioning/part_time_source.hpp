/**************************************************************************/
/* part_time_source.hpp                                                   */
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
 * @file part_time_source.hpp
 * @brief Declares PartTimeSource, which gives the partitioner an executor's time by size and its launch latency.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/operation_kind.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/partitioning/speed_curve.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /** @brief Gives the seconds an executor takes by size for a kind of work, and its launch latency. */
        class SUSHIRUNTIME_API PartTimeSource
        {
            public:
                /** @brief Destroys the source through the pointer a partitioner holds. */
                virtual ~PartTimeSource() = default;

                /** @brief Returns the seconds of device and kind by operations; empty when device cannot be priced. */
                [[nodiscard]] virtual SpeedCurve curve(const PlannedExecutor& device, OperationKind kind) const = 0;

                /** @brief Returns the seconds before a part's first operation runs on device; zero when unmeasured. */
                [[nodiscard]] virtual double launch_seconds(const PlannedExecutor& device) const = 0;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
