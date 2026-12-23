/**************************************************************************/
/* target_pick.hpp                                                        */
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
 * @file target_pick.hpp
 * @brief Declares pick_by_target(), which finds the worker a placement rule names.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    struct PlacementTarget;

    namespace Distributed
    {
        class WorkerDirectory;

        /** @brief Names what pick_by_target() found. */
        enum class TargetStatus : std::uint8_t
        {
            Picked, /**< A matching worker with room took the task. */
            Busy,   /**< Every matching worker is at its max_jobs. */
            Absent, /**< No alive worker matches the target and has the kernel. */
        };

        /** @brief Carries the outcome of pick_by_target(). */
        struct TargetPick
        {
            TargetStatus status = TargetStatus::Absent; /**< What was found. */
            PeerID worker;                              /**< The worker; set when Picked. */
            std::size_t device_index = 0;               /**< Its device; set when Picked. */
        };

        /**
         * @brief Takes a slot on the first worker, by rising id, that a rule's target names.
         *
         * A worker matches when its facts match the machine part, it has a kernel for
         * @p operation, it takes any task at all and the device part picks one of its devices.
         */
        [[nodiscard]] SUSHIRUNTIME_API TargetPick pick_by_target(WorkerDirectory& directory,
                                                                 const PlacementTarget& target,
                                                                 OperationID operation);
    } // namespace Distributed
} // namespace SushiRuntime
