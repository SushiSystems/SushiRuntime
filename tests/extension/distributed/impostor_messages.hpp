/**************************************************************************/
/* impostor_messages.hpp                                                  */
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
 * @file impostor_messages.hpp
 * @brief Builds the handshake messages of an end that does not know the secret.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <SushiRuntime/wire/handshake_messages.hpp>

namespace SushiRuntime::Distributed::Test
{
    /** @brief Returns a HELLO whose key agrees with any other: the base point of the curve. */
    [[nodiscard]] inline Wire::HelloMessage impostor_hello()
    {
        Wire::HelloMessage hello;
        hello.worker_key[0] = std::byte{9};
        return hello;
    }

    /** @brief Returns a CHALLENGE with the same key and a proof of 32 zeros. */
    [[nodiscard]] inline Wire::ChallengeMessage impostor_challenge()
    {
        Wire::ChallengeMessage challenge;
        challenge.master_key[0] = std::byte{9};
        return challenge;
    }
} // namespace SushiRuntime::Distributed::Test
