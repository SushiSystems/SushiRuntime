/**************************************************************************/
/* foreign_bytes.hpp                                                      */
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
 * @file foreign_bytes.hpp
 * @brief Builds what the other end of a link sends when it speaks another protocol.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string_view>
#include <vector>

#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

namespace SushiRuntime::Distributed::Test
{
    /** @brief Returns the request a web browser would send, which opens no frame. */
    [[nodiscard]] inline std::vector<std::byte> bytes_of_no_frame()
    {
        constexpr std::string_view K_REQUEST = "GET / HTTP/1.1\r\n\r\n";
        std::vector<std::byte> bytes;
        for (const char letter : K_REQUEST)
            bytes.push_back(static_cast<std::byte>(letter));
        return bytes;
    }

    /** @brief Returns a whole frame of zeros whose header names a protocol version. */
    [[nodiscard]] inline std::vector<std::byte> frame_of_version(std::uint16_t version,
                                                                 MessageType type,
                                                                 std::uint32_t payload_bytes)
    {
        std::vector<std::byte> bytes;
        Wire::append_frame_header(Wire::FrameHeader{version, type, 0, payload_bytes}, bytes);
        bytes.resize(bytes.size() + payload_bytes);
        return bytes;
    }
} // namespace SushiRuntime::Distributed::Test
