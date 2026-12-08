/**************************************************************************/
/* whole_output_landing.hpp                                               */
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
 * @file whole_output_landing.hpp
 * @brief Declares WholeOutputLanding, which lands the outputs of a task that runs a whole node.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <memory>

#include <SushiRuntime/buffer_exchange/output_landing.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class OutputTransferTable;

        /**
         * @brief Lands each output of a whole task from offset 0 to its size, on the lowest device that holds the
         *        buffer; offset 0 or the next expected offset is accepted, anything else discards the transfer.
         */
        class WholeOutputLanding final : public OutputLanding
        {
            public:
                /** @brief Builds a landing with no transfer. */
                WholeOutputLanding();

                /** @brief Destroys the landing. */
                ~WholeOutputLanding() override;

                WholeOutputLanding(const WholeOutputLanding&) = delete;
                WholeOutputLanding& operator=(const WholeOutputLanding&) = delete;

                /** @brief Writes one chunk in order, or refuses it and discards the transfer. */
                [[nodiscard]] ChunkStatus apply(LandingContext& context, PeerID from,
                                                const Wire::BufferChunkMessage& chunk, bool last_chunk) override;

                /** @brief Returns whether each output arrived whole at its dispatched size, then forgets the task. */
                [[nodiscard]] bool finish(LandingContext& context, std::uint64_t task_id,
                                          span<const BufferHandle> outputs) override;

                /** @brief Forgets every transfer of a task. */
                void forget(LandingContext& context, std::uint64_t task_id) noexcept override;

                /** @brief Returns nothing: a whole task reads the lowest device that holds each buffer. */
                [[nodiscard]] std::optional<std::size_t> input_device(GlobalHandle id,
                                                                      std::uint32_t version) const override;

            private:
                /// @brief Next expected offset of every incoming transfer, by task and buffer.
                std::unique_ptr<OutputTransferTable> transfers_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
