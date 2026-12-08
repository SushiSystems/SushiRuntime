/**************************************************************************/
/* part_transfer_table.hpp                                                */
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
 * @file part_transfer_table.hpp
 * @brief Declares PartTransferTable, the progress of the outputs of each part a worker runs, run by run.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <unordered_map>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        enum class ChunkStatus : std::uint8_t;

        /**
         * @brief Holds, for each task that is a part, the device its bytes land on, its inputs, and how far each
         *        output has come through the runs its dispatch declared.
         *
         * It has no lock of its own; BufferExchange calls it under its mutex.
         */
        class PartTransferTable final
        {
            public:
                /** @brief Names where one chunk of a part's output lands. */
                struct Step
                {
                    std::uint64_t task_id = 0;    /**< The task the bytes belong to. */
                    GlobalHandle id;              /**< The buffer the bytes go into. */
                    std::uint64_t size_bytes = 0; /**< The whole size the chunk declares. */
                    std::uint64_t offset = 0;     /**< The position of the chunk's first byte. */
                    std::uint64_t length = 0;     /**< The bytes of the chunk. */
                    bool last = false;            /**< Whether the chunk closes the output. */
                };

                /** @brief Records a part's device, inputs and output runs, replacing what the task had. */
                void declare(std::uint64_t task_id, std::size_t device, span<const BufferHandle> inputs,
                             span<const BufferHandle> outputs, span<const ByteRuns> runs);

                /** @brief Returns whether @p task_id is a declared part. */
                [[nodiscard]] bool is_part(std::uint64_t task_id) const noexcept;

                /** @brief Returns the device a declared part's bytes land on, or nothing for another task. */
                [[nodiscard]] std::optional<std::size_t> device_of(std::uint64_t task_id) const noexcept;

                /** @brief Returns the device a declared part reads version @p version of @p id from, or nothing. */
                [[nodiscard]] std::optional<std::size_t> input_device(GlobalHandle id,
                                                                      std::uint32_t version) const noexcept;

                /**
                 * @brief Moves an output of a part forward by one chunk.
                 * @return Applied or Completed when the chunk is the next of its runs; Gap, with the output's
                 *         progress started over, for a chunk inside the runs but out of order; Malformed for a
                 *         chunk outside the declared runs, of a buffer the part does not write, of another size,
                 *         or whose last-chunk flag does not close the runs.
                 */
                [[nodiscard]] ChunkStatus advance(const Step& step);

                /** @brief Forgets a part and returns whether each of its outputs came through every run. */
                [[nodiscard]] bool take(std::uint64_t task_id) noexcept;

                /** @brief Forgets a part, if it is one. */
                void forget(std::uint64_t task_id) noexcept;

            private:
                /** @brief Holds how far one output of a part has come. */
                struct Output
                {
                    BufferHandle handle;           /**< The buffer, version and size the part writes. */
                    ByteRuns runs;                 /**< The bytes the part sends. */
                    std::uint64_t run = 0;         /**< The run the next chunk belongs to. */
                    std::uint64_t in_run = 0;      /**< The bytes of that run already in place. */
                };

                /** @brief Holds one part. */
                struct Part
                {
                    std::size_t device = 0;            /**< The device its bytes are read from and land on. */
                    std::vector<BufferHandle> inputs;  /**< The inputs it reads. */
                    std::vector<Output> outputs;       /**< Its outputs, in dispatch order. */
                };

                /// @brief Parts by the id of their task.
                std::unordered_map<std::uint64_t, Part> parts_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
