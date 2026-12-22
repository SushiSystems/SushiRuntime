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
 * @brief Declares dispatch_device(), the device the command group being built runs on.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
 */

#pragma once

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    /**
     * @brief Returns the device the command group being built on this thread runs on.
     *
     * A raw command group plans its launch by it: the runtime picks the device at dispatch.
     * @return Null outside a command group; the pointer is valid until the command group returns.
     * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
     */
    [[nodiscard]] SUSHIRUNTIME_API const sycl::device* dispatch_device() noexcept;
} // namespace SushiRuntime
