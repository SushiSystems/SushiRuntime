/**************************************************************************/
/* rebuild_order.hpp                                                      */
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
 * @file rebuild_order.hpp
 * @brief Declares order_for_rebuild(), which puts the producers of lost data first.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstddef>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/pending_tasks/pending_tasks.hpp>

#include <SushiRuntime/offload_coordination/producer_table.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Moves the producers of lost instances to the front of @p tasks.
         *
         * The producers keep the handle order of @p lost, each once; the other tasks keep
         * their order after them. A producer missing from @p tasks was taken by another
         * removal, which returns it to the scheduler itself.
         * @return The number of lost instances whose producer is not in @p tasks.
         */
        SUSHIRUNTIME_API std::size_t order_for_rebuild(SushiRuntime::span<const LostInstance> lost,
                                                       std::vector<PendingTask>& tasks);
    } // namespace Distributed
} // namespace SushiRuntime
