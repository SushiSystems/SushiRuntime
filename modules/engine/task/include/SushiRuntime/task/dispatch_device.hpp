/**************************************************************************/
/* dispatch_device.hpp                                                    */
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
 * @file dispatch_device.hpp
 * @brief Declares DispatchDeviceScope, which names the device the command group being built runs on.
 * @author Mustafa Garip
 * @see modules/engine/task/README.md
 */

#pragma once

#include <sycl/sycl.hpp>
#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Makes a device the one the command groups built on the calling thread run on,
         *        until the scope ends. Scopes nest.
         * @see modules/engine/task/README.md
         */
        class DispatchDeviceScope final
        {
            public:
                /** @brief Opens the scope over @p device, which outlives it. */
                explicit DispatchDeviceScope(const sycl::device& device) noexcept
                    : previous_(slot())
                {
                    slot() = &device;
                }

                DispatchDeviceScope(const DispatchDeviceScope&) = delete;
                DispatchDeviceScope& operator=(const DispatchDeviceScope&) = delete;
                DispatchDeviceScope(DispatchDeviceScope&&) = delete;
                DispatchDeviceScope& operator=(DispatchDeviceScope&&) = delete;

                /** @brief Restores the scope that was open before this one. */
                ~DispatchDeviceScope()
                {
                    slot() = previous_;
                }

                /** @brief Returns the device of the open scope of this thread, or null when none is open. */
                [[nodiscard]] static const sycl::device* current() noexcept { return slot(); }

            private:
                /** @brief Returns the slot that holds this thread's open device. */
                SUSHIRUNTIME_API static const sycl::device*& slot() noexcept;

                /** @brief The device that was open when this scope started. */
                const sycl::device* previous_;
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
