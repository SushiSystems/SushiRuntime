/**************************************************************************/
/* handshake_example.hpp                                                  */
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
 * @file handshake_example.hpp
 * @brief Holds the secret and the key pairs the handshake tests share.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>
#include <string_view>
#include <vector>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/link_security/handshake_key.hpp>
#include <SushiRuntime/link_security/x25519.hpp>

#include "support/octet_text.hpp"

namespace TestSupport
{

/** @brief Returns the secret of the example: the octets 0 to 31. */
[[nodiscard]] inline std::vector<std::uint8_t> example_secret()
{
    return counting(0x00, 32);
}

/** @brief Returns a key pair out of the text of its two halves. */
[[nodiscard]] inline SushiRuntime::Distributed::HandshakeKey
key_from_hex(std::string_view private_half, std::string_view public_half)
{
    using namespace SushiRuntime::Distributed;
    return HandshakeKey{X25519Secret(array_from_hex<K_X25519_BYTES>(private_half)),
                        array_from_hex<K_X25519_BYTES>(public_half)};
}

/** @brief Returns the worker's key pair of the example; its private half is 32 times 0x11. */
[[nodiscard]] inline SushiRuntime::Distributed::HandshakeKey example_worker_key()
{
    return key_from_hex("1111111111111111111111111111111111111111111111111111111111111111",
                        "7b4e909bbe7ffe44c465a220037d608ee35897d31ef972f07f74892cb0f73f13");
}

/** @brief Returns the master's key pair of the example; its private half is 32 times 0x22. */
[[nodiscard]] inline SushiRuntime::Distributed::HandshakeKey example_master_key()
{
    return key_from_hex("2222222222222222222222222222222222222222222222222222222222222222",
                        "0faa684ed28867b97f4a6a2dee5df8ce974e76b7018e3f22a1c4cf2678570f20");
}

/** @brief Returns the value the two key pairs of the example share. */
[[nodiscard]] inline SushiRuntime::Distributed::X25519Secret example_shared_value()
{
    using namespace SushiRuntime::Distributed;
    return X25519Secret(array_from_hex<K_X25519_BYTES>(
        "9e004098efc091d4ec2663b4e9f5cfd4d7064571690b4bea97ab146ab9f35056"));
}

/** @brief Returns a source that gives one key pair at every call. */
[[nodiscard]] inline SushiRuntime::Distributed::HandshakeKeySource
always(SushiRuntime::Distributed::HandshakeKey key)
{
    return [key]
    {
        return SushiRuntime::Result<SushiRuntime::Distributed::HandshakeKey>(key);
    };
}

/** @brief Returns a source that has no random numbers. */
[[nodiscard]] inline SushiRuntime::Distributed::HandshakeKeySource never()
{
    return []() -> SushiRuntime::Result<SushiRuntime::Distributed::HandshakeKey>
    {
        return SushiRuntime::make_error(
            SushiRuntime::Error{SushiRuntime::ErrorCode::Unsupported, "no random numbers"});
    };
}

} // namespace TestSupport
