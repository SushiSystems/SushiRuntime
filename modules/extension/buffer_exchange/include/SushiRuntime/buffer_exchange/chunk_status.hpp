/**************************************************************************/
/* chunk_status.hpp                                                       */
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
 * @file chunk_status.hpp
 * @brief Declares ChunkStatus, what became of one chunk of a task's output.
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
         * @brief Names what BufferExchange::apply_output_chunk() did with a chunk.
         */
        enum class ChunkStatus : std::uint8_t
        {
            Applied,    /**< The bytes are in the buffer; more chunks are expected. */
            Completed,  /**< The bytes are in the buffer and the output is whole. */
            Stale,      /**< The chunk names another version than its task writes. */
            Gone,       /**< The buffer is not shared any more; nothing was written. */
            Gap,        /**< The bytes are not the next expected; the output starts over. */
            Malformed,  /**< Wrong purpose, buffer, size or flag, or bytes not of the task. */
            Failed,     /**< The device refused the write; the output starts over. */
            Unexpected, /**< No task in flight there has the chunk's id; nothing was written. */
        };
    } // namespace Distributed
} // namespace SushiRuntime
