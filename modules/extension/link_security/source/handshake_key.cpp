/**************************************************************************/
/* handshake_key.cpp                                                      */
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
 * @file handshake_key.cpp
 * @brief Defines draw_handshake_key().
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#include <SushiRuntime/link_security/handshake_key.hpp>

#include <SushiRuntime/link_security/random_octets.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        Result<HandshakeKey> draw_handshake_key()
        {
            HandshakeKey key;
            const Result<void> drawn = draw_random_octets(key.private_half.bytes());
            if (!drawn)
                return make_error(drawn.error());
            key.public_half = x25519_public_key(key.private_half);
            return key;
        }
    } // namespace Distributed
} // namespace SushiRuntime
