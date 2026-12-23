/**************************************************************************/
/* planning_executors.hpp                                                 */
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
 * @file planning_executors.hpp
 * @brief Declares PlanningExecutors, the executors one plan of a graph is made over.
 * @see modules/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>
#include <memory>
#include <vector>

#include <SushiRuntime/partitioning/partition_problem.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        class LinkedExecutorSource;

        /** @brief Holds the executors one plan is made over, and the source of those behind a link. */
        struct PlanningExecutors
        {
            std::vector<PartitionDevice> devices;               /**< The runtime's devices, device i at index i, then the linked ones. */
            std::shared_ptr<const LinkedExecutorSource> linked; /**< Listed the linked ones; null when there is none. */
            std::uint64_t linked_generation = 0;                /**< The source's generation before it listed them. */
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
