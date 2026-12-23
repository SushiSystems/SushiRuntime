/**************************************************************************/
/* link_keys.cpp                                                          */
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
 * @file link_keys.cpp
 * @brief Implements the derivation of a connection's proofs and keys.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#include <SushiRuntime/link_security/link_keys.hpp>

#include <algorithm>
#include <string_view>

#include <SushiRuntime/link_security/hkdf_sha256.hpp>
#include <SushiRuntime/link_security/secret_bytes.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Selects the proof of the master. */
            constexpr std::string_view K_MASTER_PROOF_LABEL = "SRDP7 master proof";

            /** @brief Selects the proof of the worker. */
            constexpr std::string_view K_WORKER_PROOF_LABEL = "SRDP7 worker proof";

            /** @brief Selects the key of the frames the master sends. */
            constexpr std::string_view K_MASTER_KEY_LABEL = "SRDP7 master frames";

            /** @brief Selects the key of the frames the worker sends. */
            constexpr std::string_view K_WORKER_KEY_LABEL = "SRDP7 worker frames";

            /** @brief Fills @p output with the value a label selects. */
            void derive(const Sha256Digest& pseudorandom_key, std::string_view label,
                        span<std::uint8_t> output) noexcept
            {
                hkdf_expand(pseudorandom_key,
                            span<const std::uint8_t>(
                                reinterpret_cast<const std::uint8_t*>(label.data()), label.size()),
                            output);
            }
        } // namespace

        LinkKeys derive_link_keys(span<const std::uint8_t> secret,
                                  const X25519Secret& shared_value,
                                  const X25519Point& worker_key,
                                  const X25519Point& master_key) noexcept
        {
            std::array<std::uint8_t, 2 * K_X25519_BYTES> salt;
            std::copy(master_key.begin(), master_key.end(),
                      std::copy(worker_key.begin(), worker_key.end(), salt.begin()));
            Sha256Digest of_secret =
                hkdf_extract(span<const std::uint8_t>(salt.data(), salt.size()), secret);
            Sha256Digest pseudorandom_key =
                hkdf_extract(span<const std::uint8_t>(of_secret.data(), of_secret.size()),
                             shared_value.bytes());
            wipe_bytes(of_secret.data(), of_secret.size());

            LinkKeys keys;
            derive(pseudorandom_key, K_MASTER_PROOF_LABEL,
                   span<std::uint8_t>(keys.master_proof.data(), keys.master_proof.size()));
            derive(pseudorandom_key, K_WORKER_PROOF_LABEL,
                   span<std::uint8_t>(keys.worker_proof.data(), keys.worker_proof.size()));
            derive(pseudorandom_key, K_MASTER_KEY_LABEL, keys.master_key.bytes());
            derive(pseudorandom_key, K_WORKER_KEY_LABEL, keys.worker_key.bytes());
            wipe_bytes(pseudorandom_key.data(), pseudorandom_key.size());
            return keys;
        }
    } // namespace Distributed
} // namespace SushiRuntime
