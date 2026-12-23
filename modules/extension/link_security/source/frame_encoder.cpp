/**************************************************************************/
/* frame_encoder.cpp                                                      */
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
 * @file frame_encoder.cpp
 * @brief Implements FrameEncoder: the header, then the seal over header and payload.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/frame_encoder.hpp>

#include <cstdint>

#include <SushiRuntime/wire/wire_frame.hpp>

#include <SushiRuntime/link_security/octet_conversion.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        FrameEncoder::FrameEncoder(const std::optional<DirectionKeys>& keys)
        {
            if (keys.has_value())
                sealer_.emplace(keys->send);
        }

        void FrameEncoder::encode(OutboundFrame& frame, std::vector<std::byte>& header)
        {
            std::vector<std::byte>& payload = frame.payload;
            header.clear();
            Wire::append_frame_header(
                Wire::FrameHeader{Wire::K_PROTOCOL_VERSION, frame.type, frame.flags,
                                  static_cast<std::uint32_t>(payload.size())},
                header);
            if (!sealer_.has_value())
                return;

            const auto tag = to_wire(sealer_->seal({header.data(), header.size()},
                                                   {payload.data(), payload.size()}));
            payload.insert(payload.end(), tag.begin(), tag.end());
        }
    } // namespace Distributed
} // namespace SushiRuntime
