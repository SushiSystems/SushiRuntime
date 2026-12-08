/**************************************************************************/
/* dispatch_options.hpp                                                   */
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
 * @file dispatch_options.hpp
 * @brief Declares options_of(), the NodeOptions a registered kernel is handed for a dispatch.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Returns the options a kernel is handed for @p dispatch.
         * @return A value that borrows the name and the parameters of @p dispatch, so it is used before the
         *         dispatch is destroyed.
         */
        [[nodiscard]] inline NodeOptions options_of(const Wire::TaskDispatchMessage& dispatch) noexcept
        {
            NodeOptions options;
            options.name = dispatch.name;
            options.operation = dispatch.operation;
            options.parameters =
                SushiRuntime::span<const std::uint64_t>(dispatch.parameters.data(), dispatch.parameters.size());
            return options;
        }
    } // namespace Distributed
} // namespace SushiRuntime
