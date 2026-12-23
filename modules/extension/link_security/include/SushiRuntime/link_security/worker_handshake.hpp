/**************************************************************************/
/* worker_handshake.hpp                                                   */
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
 * @file worker_handshake.hpp
 * @brief Declares WorkerHandshake, the worker's part: it sends HELLO and answers CHALLENGE.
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
         * @brief Opens with HELLO and answers CHALLENGE once the master has proved the secret.
         *
         * A master with another secret sees no proof of the worker.
         */
        class SUSHIRUNTIME_API WorkerHandshake final : public LinkHandshake
        {
            public:
                /**
                 * @brief Prepares one side of one connection.
                 * @param secret Outlives the handshake.
                 * @param keys Called once, for the key pair of this connection.
                 */
                explicit WorkerHandshake(SushiRuntime::span<const std::uint8_t> secret,
                                         HandshakeKeySource keys = draw_handshake_key);

                /** @brief Ends the part; its private key wipes itself. */
                ~WorkerHandshake() override;

                WorkerHandshake(const WorkerHandshake&) = delete;
                WorkerHandshake& operator=(const WorkerHandshake&) = delete;
                WorkerHandshake(WorkerHandshake&&) = delete;
                WorkerHandshake& operator=(WorkerHandshake&&) = delete;

                /** @brief Draws the key pair and replies HELLO. */
                [[nodiscard]] HandshakeStep open() override;

                /** @brief Returns the bytes missing of CHALLENGE. */
                [[nodiscard]] std::size_t wanted() const noexcept override;

                /** @brief Takes bytes of the master; replies PROOF to the right CHALLENGE. */
                [[nodiscard]] HandshakeStep take(
                    SushiRuntime::span<const std::byte> bytes) override;

            private:
                struct State;

                /** @brief Judges the master's proof and answers with the worker's. */
                [[nodiscard]] HandshakeStep answer_challenge() const;

                /// @brief The secret, the key pair and the frame that is due.
                std::unique_ptr<State> state_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
