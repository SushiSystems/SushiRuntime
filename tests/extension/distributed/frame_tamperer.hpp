/**************************************************************************/
/* frame_tamperer.hpp                                                     */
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
 * @file frame_tamperer.hpp
 * @brief Declares FrameTamperer, which spoils one frame of a sealed link on its way.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <utility>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/link_security/poly1305.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

#include "stream_editor.hpp"
#include "tamper_order.hpp"

namespace SushiRuntime::Distributed::Test
{
    /** @brief Cuts one direction of a link with a secret into frames and spoils the one ordered. */
    class FrameTamperer final : public StreamEditor
    {
        public:
            /** @brief Reads its orders from @p order, which the test shares. */
            explicit FrameTamperer(std::shared_ptr<TamperOrder> order) : order_(std::move(order))
            {

            }

            /** @brief Returns the whole frames of the bytes so far and holds the rest back. */
            [[nodiscard]] std::vector<std::byte> edit(
                SushiRuntime::span<const std::byte> bytes) override
            {
                held_.insert(held_.end(), bytes.begin(), bytes.end());
                std::vector<std::byte> edited;
                for (std::optional<WholeFrame> frame = take_frame(); frame.has_value();
                     frame = take_frame())
                    forward(std::move(*frame), edited);
                return edited;
            }

        private:
            /** @brief Holds a frame all of whose bytes have arrived. */
            struct WholeFrame
            {
                std::vector<std::byte> bytes; /**< The header, the payload and the tag. */
                bool is_sealed = false;       /**< Whether it carries a tag. */
            };

            /** @brief Takes the first frame held, or nothing before all of it is here. */
            [[nodiscard]] std::optional<WholeFrame> take_frame()
            {
                Wire::FrameHeader header;
                if (held_.size() < Wire::K_FRAME_HEADER_BYTES ||
                    Wire::decode_frame_header({held_.data(), Wire::K_FRAME_HEADER_BYTES},
                                              header) != Wire::FrameStatus::Ok)
                    return std::nullopt;

                WholeFrame frame;
                frame.is_sealed = header.type != MessageType::Hello &&
                                  header.type != MessageType::Challenge &&
                                  header.type != MessageType::Proof;
                const std::size_t size = Wire::K_FRAME_HEADER_BYTES + header.payload_length +
                                         (frame.is_sealed ? sizeof(CipherTag) : 0);
                if (held_.size() < size)
                    return std::nullopt;

                const auto end = held_.begin() + static_cast<std::ptrdiff_t>(size);
                frame.bytes.assign(held_.begin(), end);
                held_.erase(held_.begin(), end);
                return frame;
            }

            /** @brief Appends a frame, spoiled when it is sealed and an order is open. */
            void forward(WholeFrame frame, std::vector<std::byte>& out)
            {
                const std::optional<Tampering> tampering =
                    frame.is_sealed ? order_->take() : std::nullopt;
                if (tampering == Tampering::Drop)
                    return;

                if (tampering == Tampering::Change)
                    frame.bytes.back() ^= std::byte{1};
                if (tampering == Tampering::Repeat)
                    out.insert(out.end(), frame.bytes.begin(), frame.bytes.end());
                out.insert(out.end(), frame.bytes.begin(), frame.bytes.end());
            }

            /// @brief What the test wants done.
            std::shared_ptr<TamperOrder> order_;

            /// @brief The start of a frame whose rest has not arrived.
            std::vector<std::byte> held_;
    };
} // namespace SushiRuntime::Distributed::Test
