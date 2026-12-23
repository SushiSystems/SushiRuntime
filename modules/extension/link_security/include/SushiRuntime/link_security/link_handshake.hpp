/**************************************************************************/
/* link_handshake.hpp                                                     */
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
 * @file link_handshake.hpp
 * @brief Declares LinkHandshake, how one end of a new connection proves the secret.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/link_security/chacha20.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Names how far a handshake has come. */
        enum class HandshakeState : std::uint8_t
        {
            Open,    /**< The side waits for more bytes. */
            Proven,  /**< The other end holds the same secret. */
            Refused, /**< The handshake has failed and the connection is to be closed. */
        };

        /** @brief Holds the keys of a proven connection as one of its ends uses them. */
        struct DirectionKeys
        {
            CipherKey send;    /**< Seals what this end sends. */
            CipherKey receive; /**< Opens what this end receives. */
        };

        /** @brief Holds what the bytes a side has just taken led to. */
        struct HandshakeStep
        {
            /** @brief Holds how far the handshake has come. */
            HandshakeState state = HandshakeState::Open;

            /** @brief Holds the frame to send now, in any state; empty for none. */
            std::vector<std::byte> reply;

            /** @brief Holds the keys once proven; nothing when the secret is empty. */
            std::optional<DirectionKeys> keys;

            /** @brief Says why the handshake was refused; its endpoint is empty. */
            PeerRefusal refusal;
        };

        /**
         * @brief Runs one end's part of a handshake on bytes alone.
         *
         * It holds no socket and no time: whoever moves the bytes closes the connection on
         * Refused and at the handshake's limit.
         */
        class LinkHandshake
        {
            public:
                /** @brief Ends the part. */
                virtual ~LinkHandshake() = default;

                /**
                 * @brief Starts this side: its reply is the frame it sends before it reads one.
                 * @pre No other member has been called.
                 */
                [[nodiscard]] virtual HandshakeStep open() = 0;

                /**
                 * @brief Returns how many bytes to read next, which is above 0 while Open.
                 *
                 * No byte after the handshake is counted, so none of them is read too early.
                 */
                [[nodiscard]] virtual std::size_t wanted() const noexcept = 0;

                /**
                 * @brief Takes the next bytes of the other end.
                 * @param bytes At most wanted() of them.
                 * @pre open() was called, and no step has been Proven or Refused.
                 */
                [[nodiscard]] virtual HandshakeStep take(
                    SushiRuntime::span<const std::byte> bytes) = 0;

            protected:
                LinkHandshake() = default;
                LinkHandshake(const LinkHandshake&) = default;
                LinkHandshake& operator=(const LinkHandshake&) = default;
                LinkHandshake(LinkHandshake&&) = default;
                LinkHandshake& operator=(LinkHandshake&&) = default;
        };
    } // namespace Distributed
} // namespace SushiRuntime
