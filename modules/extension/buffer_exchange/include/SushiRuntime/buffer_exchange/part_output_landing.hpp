/**************************************************************************/
/* part_output_landing.hpp                                                */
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
 * @file part_output_landing.hpp
 * @brief Declares PartOutputLanding, which lands the outputs of a task that runs one part of a split node.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/machine/byte_runs.hpp>

#include <SushiRuntime/buffer_exchange/output_landing.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class PartTransferTable;

        /**
         * @brief Lands each output of one part into the instance on the part's device, only inside its runs and
         *        in run order, and serves the part's inputs from that device.
         */
        class SUSHIRUNTIME_API PartOutputLanding final : public OutputLanding
        {
            public:
                /**
                 * @brief Builds the landing of task @p task_id.
                 * @param device The device whose instance the part reads and writes.
                 * @param runs One per output, as the dispatch declares them.
                 */
                PartOutputLanding(std::uint64_t task_id, std::size_t device, span<const BufferHandle> inputs,
                                  span<const BufferHandle> outputs, span<const ByteRuns> runs);

                /** @brief Destroys the landing. */
                ~PartOutputLanding() override;

                PartOutputLanding(const PartOutputLanding&) = delete;
                PartOutputLanding& operator=(const PartOutputLanding&) = delete;

                /** @brief Writes one chunk that is the next bytes of a declared run, or refuses it. */
                [[nodiscard]] ChunkStatus apply(LandingContext& context, PeerID from,
                                                const Wire::BufferChunkMessage& chunk, bool last_chunk) override;

                /** @brief Returns whether each output came through every run, then forgets the part. */
                [[nodiscard]] bool finish(LandingContext& context, std::uint64_t task_id,
                                          span<const BufferHandle> outputs) override;

                /** @brief Forgets the part. */
                void forget(LandingContext& context, std::uint64_t task_id) noexcept override;

                /** @brief Returns the part's device when it reads this version of @p id, or nothing. */
                [[nodiscard]] std::optional<std::size_t> input_device(GlobalHandle id,
                                                                      std::uint32_t version) const override;

            private:
                /// @brief The part's device, inputs and run progress.
                std::unique_ptr<PartTransferTable> parts_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
