/**************************************************************************/
/* frame_decoder.cpp                                                      */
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
 * @file frame_decoder.cpp
 * @brief Implements FrameDecoder: the check of the header, then the check of the seal.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/frame_decoder.hpp>

#include <algorithm>
#include <cstdint>
#include <string>

#include <SushiRuntime/link_security/poly1305.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        FrameDecoder::FrameDecoder(const std::optional<DirectionKeys>& keys)
        {
            if (keys.has_value())
                opener_.emplace(keys->receive);
        }

        std::optional<PeerLoss> FrameDecoder::take_header(
            SushiRuntime::span<const std::byte> bytes)
        {
            const Wire::FrameStatus status = Wire::decode_frame_header(bytes, header_);
            if (status != Wire::FrameStatus::Ok)
                return PeerLoss{PeerLossCause::MalformedFrame,
                                Wire::describe_refused_header(status, bytes)};

            std::copy_n(bytes.begin(), header_bytes_.size(), header_bytes_.begin());
            return std::nullopt;
        }

        const Wire::FrameHeader& FrameDecoder::header() const noexcept
        {
            return header_;
        }

        std::size_t FrameDecoder::body_bytes() const noexcept
        {
            const std::size_t tag_bytes = opener_.has_value() ? CipherTag().size() : 0;
            return header_.payload_length + tag_bytes;
        }

        std::optional<PeerLoss> FrameDecoder::take_body(SushiRuntime::span<std::byte> body)
        {
            if (!opener_.has_value())
                return std::nullopt;

            CipherTag tag;
            std::transform(body.begin() + header_.payload_length, body.end(), tag.begin(),
                           [](std::byte value)
                           {
                               return std::to_integer<std::uint8_t>(value);
                           });
            if (opener_->open({header_bytes_.data(), header_bytes_.size()},
                              {body.data(), header_.payload_length}, tag))
                return std::nullopt;
            return PeerLoss{PeerLossCause::BadSeal,
                            "the seal of a frame with " +
                                std::to_string(header_.payload_length) +
                                " payload bytes does not match"};
        }
    } // namespace Distributed
} // namespace SushiRuntime
