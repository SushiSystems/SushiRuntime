/**************************************************************************/
/* output_writer.hpp                                                      */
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
 * @file output_writer.hpp
 * @brief Declares OutputWriter, how the bytes of one output reach its buffer.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/span.hpp>

#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds the next bytes of an output. */
        struct OutputPiece
        {
            std::uint64_t offset = 0;    /**< Where the bytes go in the buffer. */
            span<const std::byte> bytes; /**< The bytes; they live for the call. */
            std::uint64_t run_left = 0;  /**< How many bytes of their run come after them. */
        };

        /** @brief Puts the bytes of one output into its buffer; it gets them in run order. */
        class OutputWriter
        {
            public:
                virtual ~OutputWriter() = default;

                OutputWriter(const OutputWriter&) = delete;
                OutputWriter& operator=(const OutputWriter&) = delete;
                OutputWriter(OutputWriter&&) = delete;
                OutputWriter& operator=(OutputWriter&&) = delete;

                /**
                 * @brief Takes the next bytes.
                 * @return Anything but Ok when bytes were lost; the output then starts over.
                 */
                [[nodiscard]] virtual BufferAccessStatus take(SharedBuffers& buffers,
                                                              const OutputPiece& piece) = 0;

                /** @brief Drops what is not in the buffer and expects the first bytes again. */
                virtual void start_over() noexcept = 0;

                /**
                 * @brief Writes what is not in the buffer yet, once the task has finished.
                 * @pre Every byte of the output was taken.
                 * @return False when the buffer refused some of it.
                 */
                [[nodiscard]] virtual bool settle(SharedBuffers& buffers) const = 0;

            protected:
                OutputWriter() = default;
        };
    } // namespace Distributed
} // namespace SushiRuntime
