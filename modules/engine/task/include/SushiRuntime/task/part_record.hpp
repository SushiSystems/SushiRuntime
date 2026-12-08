/**************************************************************************/
/* part_record.hpp                                                        */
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
 * @file part_record.hpp
 * @brief Declares PartRecord, what one run of one part of a split node measured.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/core/operation_kind.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Holds what one part of a split node cost and when it ran, on the clocks the profiling code pairs.
         *
         * submit_ns is on the steady clock; start_ns and end_ns are on the device's event clock, which the run's
         * DeviceClock of device_index converts. A fold is never a part and leaves no record.
         */
        struct PartRecord
        {
            std::uint32_t device_index = 0;                 /**< Device of the runtime that ran the part. */
            OperationKind kind = OperationKinds::K_GENERIC; /**< Kind of the node's operations. */
            std::uint64_t operations = 0;                   /**< The part's operations, from its split's PartCost. */
            std::uint64_t submit_ns = 0;                    /**< Steady reading taken before the part was submitted. */
            std::uint64_t start_ns = 0;                     /**< When the part started, on its device's event clock. */
            std::uint64_t end_ns = 0;                       /**< When the part ended, on the same clock. */
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
