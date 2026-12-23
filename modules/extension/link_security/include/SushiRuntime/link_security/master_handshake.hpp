/**************************************************************************/
/* master_handshake.hpp                                                   */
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
 * @file master_handshake.hpp
 * @brief Declares MasterHandshake, the master's part: it answers HELLO and judges PROOF.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>

#include <SushiRuntime/link_security/handshake_key.hpp>
#include <SushiRuntime/link_security/link_handshake.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Answers a worker's HELLO with CHALLENGE and judges the PROOF that follows.
         *
         * A worker of another protocol version is told so with REJECT(version). A wrong proof
         * gets no answer, since a worker with another secret stops at CHALLENGE. The master draws
         * its key once HELLO has arrived, so a connection that says nothing costs none.
         */
        class SUSHIRUNTIME_API MasterHandshake final : public LinkHandshake
        {
            public:
                /**
                 * @brief Waits for the HELLO of one connection.
                 * @param secret Outlives the handshake.
                 * @param keys Called once, for the key pair of this connection.
                 */
                explicit MasterHandshake(SushiRuntime::span<const std::uint8_t> secret,
                                         HandshakeKeySource keys = draw_handshake_key);

                /** @brief Ends the part; its keys wipe themselves. */
                ~MasterHandshake() override;

                MasterHandshake(const MasterHandshake&) = delete;
                MasterHandshake& operator=(const MasterHandshake&) = delete;
                MasterHandshake(MasterHandshake&&) = delete;
                MasterHandshake& operator=(MasterHandshake&&) = delete;

                /** @brief Replies nothing: the worker speaks first. */
                [[nodiscard]] HandshakeStep open() override;

                /** @brief Returns the bytes missing of HELLO, then of PROOF. */
                [[nodiscard]] std::size_t wanted() const noexcept override;

                /** @brief Takes bytes of the worker; replies CHALLENGE to a whole HELLO. */
                [[nodiscard]] HandshakeStep take(
                    SushiRuntime::span<const std::byte> bytes) override;

            private:
                struct State;

                /** @brief Derives the values of the connection and replies CHALLENGE. */
                [[nodiscard]] HandshakeStep answer_hello();

                /** @brief Compares the worker's proof with the one it owes. */
                [[nodiscard]] HandshakeStep judge_proof() const;

                /// @brief The secret, the frame that is due and the derived values.
                std::unique_ptr<State> state_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
