/**************************************************************************/
/* dispatch_description.hpp                                               */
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
 * @file dispatch_description.hpp
 * @brief Declares write_description(), which copies what a TASK_DISPATCH says of its task.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstdint>
#include <string_view>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Writes the operation, the name cut to what a dispatch carries and the parameters.
         * @param name Null for a node without a name.
         */
        inline void write_description(OperationID operation, const char* name,
                                      span<const std::uint64_t> parameters,
                                      Wire::TaskDispatchMessage& message)
        {
            const std::string_view text = name != nullptr ? name : "";
            message.operation = operation;
            message.name.assign(text.substr(0, Wire::K_MAX_DISPATCH_NAME_BYTES));
            message.parameters.assign(parameters.begin(), parameters.end());
        }
    } // namespace Distributed
} // namespace SushiRuntime
