/**************************************************************************/
/* hkdf_sha256.cpp                                                        */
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
 * @file hkdf_sha256.cpp
 * @brief Implements HKDF-SHA256 on HmacSha256.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/hkdf_sha256.hpp>

#include <algorithm>

#include <SushiRuntime/link_security/hmac_sha256.hpp>
#include <SushiRuntime/link_security/secret_bytes.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        Sha256Digest hkdf_extract(span<const std::uint8_t> salt,
                                  span<const std::uint8_t> secret) noexcept
        {
            return hmac_sha256(salt, secret);
        }

        void hkdf_expand(const Sha256Digest& pseudorandom_key, span<const std::uint8_t> label,
                         span<std::uint8_t> output) noexcept
        {
            Sha256Digest block{};
            std::size_t written = 0;
            for (std::uint8_t counter = 1; written < output.size(); ++counter)
            {
                HmacSha256 authenticator(
                    span<const std::uint8_t>(pseudorandom_key.data(), pseudorandom_key.size()));
                if (written != 0)
                    authenticator.update(span<const std::uint8_t>(block.data(), block.size()));
                authenticator.update(label);
                authenticator.update(span<const std::uint8_t>(&counter, 1));
                block = authenticator.finish();

                const std::size_t taken = std::min(block.size(), output.size() - written);
                std::copy_n(block.begin(), taken, output.begin() + written);
                written += taken;
            }
            wipe_bytes(block.data(), block.size());
        }
    } // namespace Distributed
} // namespace SushiRuntime
