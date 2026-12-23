/**************************************************************************/
/* device_pick.hpp                                                        */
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
 * @file device_pick.hpp
 * @brief Declares pick_by_device(), which finds the worker's device a plan placed a part on.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstddef>
#include <optional>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    struct WorkerDevice;

    namespace Distributed
    {
        class WorkerDirectory;

        /**
         * @brief Takes a slot for one part on the worker a plan placed it on.
         * @return The device's index in the worker's own list; nothing, with no slot taken, when
         *         the worker is not alive, was refused parts, is at its max_jobs or has no such
         *         device.
         */
        [[nodiscard]] SUSHIRUNTIME_API std::optional<std::size_t>
        pick_by_device(WorkerDirectory& directory, const WorkerDevice& device);
    } // namespace Distributed
} // namespace SushiRuntime
