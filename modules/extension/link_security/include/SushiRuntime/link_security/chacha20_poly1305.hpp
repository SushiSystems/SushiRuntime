/**************************************************************************/
/* chacha20_poly1305.hpp                                                  */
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
 * @file chacha20_poly1305.hpp
 * @brief Declares ChaCha20-Poly1305 of RFC 8439, which encrypts a message and authenticates it.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/link_security/chacha20.hpp>
#include <SushiRuntime/link_security/poly1305.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Encrypts a message in place and returns the tag over it.
         * @param nonce Is used for no other message under @p key.
         * @param readable Holds bytes that travel beside the message; the tag covers them too.
         */
        [[nodiscard]] SUSHIRUNTIME_API CipherTag seal_in_place(
            const CipherKey& key, const CipherNonce& nonce, span<const std::byte> readable,
            span<std::byte> message) noexcept;

        /**
         * @brief Checks the tag of a sealed message, then decrypts the message in place.
         * @return False, with the message left as it was, when the tag does not match.
         */
        [[nodiscard]] SUSHIRUNTIME_API bool open_in_place(
            const CipherKey& key, const CipherNonce& nonce, span<const std::byte> readable,
            span<std::byte> message, const CipherTag& tag) noexcept;
    } // namespace Distributed
} // namespace SushiRuntime
