/**************************************************************************/
/* frame_decoder.hpp                                                      */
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
 * @file frame_decoder.hpp
 * @brief Declares FrameDecoder, which reads the frames a FrameEncoder wrote.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <array>
#include <cstddef>
#include <optional>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

#include <SushiRuntime/link_security/frame_opener.hpp>
#include <SushiRuntime/link_security/link_handshake.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Turns the bytes one end of a connection receives back into frames.
         *
         * Each frame takes two steps: its header, which says how many bytes follow, and those
         * bytes. A loss of either step ends the connection.
         */
        class SUSHIRUNTIME_API FrameDecoder final
        {
            public:
                /**
                 * @brief Starts at the first frame after the handshake.
                 * @param keys What the handshake gave this end; nothing with an empty secret.
                 */
                explicit FrameDecoder(const std::optional<DirectionKeys>& keys);

                /**
                 * @brief Takes the header of the next frame.
                 * @param bytes The 12 bytes of the header.
                 * @return MalformedFrame for a header the protocol does not have, or nothing.
                 */
                [[nodiscard]] std::optional<PeerLoss> take_header(
                    SushiRuntime::span<const std::byte> bytes);

                /** @brief Returns the header taken last. */
                [[nodiscard]] const Wire::FrameHeader& header() const noexcept;

                /** @brief Returns how many bytes follow that header: the payload and its tag. */
                [[nodiscard]] std::size_t body_bytes() const noexcept;

                /**
                 * @brief Checks the bytes behind the header and decrypts the payload in place.
                 * @param body The body_bytes() of them; the payload is at the front.
                 * @return BadSeal when the frame is not the one the other end sent next, or
                 *         nothing.
                 */
                [[nodiscard]] std::optional<PeerLoss> take_body(
                    SushiRuntime::span<std::byte> body);

            private:
                /// @brief Opens the frames; nothing on a connection without keys.
                std::optional<FrameOpener> opener_;

                /// @brief The header taken last, as it arrived.
                std::array<std::byte, Wire::K_FRAME_HEADER_BYTES> header_bytes_{};

                /// @brief The same header, decoded.
                Wire::FrameHeader header_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
