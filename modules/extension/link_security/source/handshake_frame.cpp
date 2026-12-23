/**************************************************************************/
/* handshake_frame.cpp                                                    */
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
 * @file handshake_frame.cpp
 * @brief Implements HandshakeFrame on the frame header of the wire format.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include "handshake_frame.hpp"

#include <string>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Describes a frame by its name and its length. */
            std::string frame_words(MessageType type, std::uint32_t payload_bytes)
            {
                return std::string(message_type_name(type)) + " of " +
                       std::to_string(payload_bytes) + " bytes";
            }
        } // namespace

        HandshakeFrame::HandshakeFrame(MessageType type, std::uint32_t payload_bytes)
            : type_(type), payload_bytes_(payload_bytes)
        {
            bytes_.reserve(Wire::K_FRAME_HEADER_BYTES + payload_bytes);
        }

        std::size_t HandshakeFrame::wanted() const noexcept
        {
            const std::size_t due = bytes_.size() < Wire::K_FRAME_HEADER_BYTES
                                        ? Wire::K_FRAME_HEADER_BYTES
                                        : Wire::K_FRAME_HEADER_BYTES + payload_bytes_;
            return due - bytes_.size();
        }

        std::optional<PeerRefusal> HandshakeFrame::add(SushiRuntime::span<const std::byte> bytes)
        {
            const bool had_header = bytes_.size() >= Wire::K_FRAME_HEADER_BYTES;
            bytes_.insert(bytes_.end(), bytes.begin(), bytes.end());
            if (had_header || bytes_.size() < Wire::K_FRAME_HEADER_BYTES)
                return std::nullopt;
            return judge_header();
        }

        bool HandshakeFrame::is_complete() const noexcept
        {
            return bytes_.size() == Wire::K_FRAME_HEADER_BYTES + payload_bytes_;
        }

        std::optional<PeerRefusal> HandshakeFrame::judge_header() const
        {
            const SushiRuntime::span<const std::byte> bytes(bytes_.data(),
                                                            Wire::K_FRAME_HEADER_BYTES);
            Wire::FrameHeader header;
            const Wire::FrameStatus status = Wire::decode_frame_header(bytes, header);

            PeerRefusal refusal;
            if (status == Wire::FrameStatus::VersionMismatch)
            {
                refusal.cause = PeerRefusalCause::VersionMismatch;
                refusal.peer_version = header.version;
                const Result<void> checked = Wire::check_protocol_version(header.version);
                if (!checked.has_value())
                    refusal.text = checked.error().message;
                return refusal;
            }

            refusal.cause = PeerRefusalCause::NotAHandshake;
            refusal.text = frame_words(type_, payload_bytes_) + " was due; ";
            if (status != Wire::FrameStatus::Ok)
            {
                refusal.text += Wire::describe_refused_header(status, bytes);
                return refusal;
            }
            if (header.type != type_ || header.payload_length != payload_bytes_)
            {
                refusal.text += "got " + frame_words(header.type, header.payload_length);
                return refusal;
            }
            return std::nullopt;
        }

        SushiRuntime::span<const std::byte> HandshakeFrame::payload() const noexcept
        {
            return {bytes_.data() + Wire::K_FRAME_HEADER_BYTES, payload_bytes_};
        }
    } // namespace Distributed
} // namespace SushiRuntime
