/**************************************************************************/
/* held_output.hpp                                                        */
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
 * @file held_output.hpp
 * @brief Declares HeldOutput, the writer of a buffer that its task also reads.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstddef>
#include <memory>

#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>

#include "output_writer.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds every byte in host memory until the task has finished, so a task that does
         *        not leaves its own input as it was.
         */
        class HeldOutput final : public OutputWriter
        {
            public:
                /**
                 * @brief Holds nothing.
                 * @param device The device whose instance the bytes are for.
                 * @param runs The bytes the output has.
                 */
                HeldOutput(GlobalHandle id, std::size_t device, const ByteRuns& runs) noexcept;

                [[nodiscard]] BufferAccessStatus take(SharedBuffers& buffers,
                                                      const OutputPiece& piece) override;

                void start_over() noexcept override;

                [[nodiscard]] bool settle(SharedBuffers& buffers) const override;

            private:
                /** @brief Makes room for every byte once; false when the host has none. */
                [[nodiscard]] bool has_room() noexcept;

                /// @brief The buffer.
                const GlobalHandle id_;

                /// @brief The device whose instance the bytes are for.
                const std::size_t device_;

                /// @brief The bytes the output has.
                const ByteRuns runs_;

                /// @brief The bytes held, run after run with no gap; null before the first.
                std::unique_ptr<std::byte[]> held_;

                /// @brief How many bytes are held.
                std::size_t filled_ = 0;
        };
    } // namespace Distributed
} // namespace SushiRuntime
