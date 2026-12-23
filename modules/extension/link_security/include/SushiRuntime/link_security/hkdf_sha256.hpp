/**************************************************************************/
/* hkdf_sha256.hpp                                                        */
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
 * @file hkdf_sha256.hpp
 * @brief Declares the two steps of HKDF-SHA256 (RFC 5869), which turn one secret into many keys.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/link_security/sha256.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Counts the most bytes hkdf_expand() derives in one call. */
        inline constexpr std::size_t K_HKDF_LARGEST_OUTPUT = 255 * K_SHA256_DIGEST_BYTES;

        /** @brief Returns the pseudorandom key of a secret: HKDF-Extract of RFC 5869. */
        [[nodiscard]] SUSHIRUNTIME_API Sha256Digest hkdf_extract(
            span<const std::uint8_t> salt, span<const std::uint8_t> secret) noexcept;

        /**
         * @brief Fills @p output with the bytes one label selects: HKDF-Expand of RFC 5869.
         * @param label Keeps the outputs of one pseudorandom key apart.
         * @pre output.size() is at most K_HKDF_LARGEST_OUTPUT.
         */
        SUSHIRUNTIME_API void hkdf_expand(const Sha256Digest& pseudorandom_key,
                                          span<const std::uint8_t> label,
                                          span<std::uint8_t> output) noexcept;
    } // namespace Distributed
} // namespace SushiRuntime
