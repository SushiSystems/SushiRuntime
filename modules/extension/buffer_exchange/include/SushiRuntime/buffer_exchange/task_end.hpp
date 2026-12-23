/**************************************************************************/
/* task_end.hpp                                                           */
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
 * @file task_end.hpp
 * @brief Declares TaskEnd, what a task that ended left in the shared buffers.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstdint>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Names what BufferExchange::finish_task() found when the task ended.
         */
        enum class TaskEnd : std::uint8_t
        {
            Whole,      /**< Every output is whole and in place. */
            Incomplete, /**< An output is not whole; each buffer the task reads is as it was. */
            Torn,       /**< A buffer the task also reads was written back only in part. */
        };
    } // namespace Distributed
} // namespace SushiRuntime
