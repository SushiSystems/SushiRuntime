/**************************************************************************/
/* handshake_key.hpp                                                      */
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
 * @file handshake_key.hpp
 * @brief Declares HandshakeKey, the key pair one side draws for one connection.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#pragma once

#include <functional>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>

#include <SushiRuntime/link_security/x25519.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds a key pair that serves one connection and is then forgotten. */
        struct HandshakeKey
        {
            /** @brief Holds the half that never leaves its side. */
            X25519Secret private_half;

            /** @brief Holds the half that travels in HELLO or CHALLENGE. */
            X25519Point public_half{};
        };

        /** @brief Produces one key pair per call, or says why it has none. */
        using HandshakeKeySource = std::function<Result<HandshakeKey>()>;

        /**
         * @brief Returns a key pair drawn from random octets; the usual HandshakeKeySource.
         * @return The pair, or Unsupported when the platform has no random source.
         */
        [[nodiscard]] SUSHIRUNTIME_API Result<HandshakeKey> draw_handshake_key();
    } // namespace Distributed
} // namespace SushiRuntime
