/**************************************************************************/
/* copy_block_limits.hpp                                                  */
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
 * @file copy_block_limits.hpp
 * @brief Declares CopyBlockLimits, how much one copy moves and what the copies may hold.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstddef>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Bounds the host memory that joins the chunks of a buffer into one device copy.
         *
         * A transfer that finds no memory left copies chunk by chunk.
         */
        struct CopyBlockLimits
        {
            /** @brief Holds the most bytes one copy moves for several chunks: 4 MiB. */
            std::size_t block_bytes = std::size_t{4} * 1024 * 1024;

            /** @brief Holds the most bytes the blocks of all transfers take at once: 256 MiB. */
            std::size_t total_bytes = std::size_t{256} * 1024 * 1024;
        };
    } // namespace Distributed
} // namespace SushiRuntime
