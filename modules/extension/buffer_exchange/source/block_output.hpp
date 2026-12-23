/**************************************************************************/
/* block_output.hpp                                                       */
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
 * @file block_output.hpp
 * @brief Declares BlockOutput, the writer of a buffer that its task only writes.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/handle/global_handle.hpp>

#include "copy_blocks.hpp"
#include "output_writer.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Joins the bytes of a run into blocks and writes each one with one copy.
         *
         * The last bytes of a run are written before take() returns, so an output that was taken
         * whole is in its buffer.
         */
        class BlockOutput final : public OutputWriter
        {
            public:
                /**
                 * @brief Holds nothing.
                 * @param device The device whose instance the bytes are for.
                 * @param blocks Hands out the memory; outlives the writer.
                 */
                BlockOutput(GlobalHandle id, std::size_t device, CopyBlocks& blocks) noexcept;

                [[nodiscard]] BufferAccessStatus take(SharedBuffers& buffers,
                                                      const OutputPiece& piece) override;

                void start_over() noexcept override;

                [[nodiscard]] bool settle(SharedBuffers& buffers) const override;

            private:
                /**
                 * @brief Adds bytes to the block, which has room for them or holds none.
                 * @return False, with nothing added, for bytes a copy of their own serves best: no
                 *         byte of their run is beside them, or there is no block for them.
                 */
                [[nodiscard]] bool join(const OutputPiece& piece) noexcept;

                /** @brief Writes the bytes of the block, if it holds any, and empties it. */
                [[nodiscard]] BufferAccessStatus write_block(SharedBuffers& buffers);

                /// @brief The buffer.
                const GlobalHandle id_;

                /// @brief The device whose instance the bytes are for.
                const std::size_t device_;

                /// @brief Hands out the memory.
                CopyBlocks& blocks_;

                /// @brief The memory the bytes of a run are joined in; none between two runs.
                CopyBlock block_;

                /// @brief Where the first byte of the block goes in the buffer.
                std::uint64_t start_ = 0;

                /// @brief How many bytes of the block are filled.
                std::size_t filled_ = 0;
        };
    } // namespace Distributed
} // namespace SushiRuntime
