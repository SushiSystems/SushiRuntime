/**************************************************************************/
/* frame_nonce.hpp                                                        */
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
 * @file frame_nonce.hpp
 * @brief Declares nonce_of_frame(), on which the sealer and the opener of a link agree.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/link_security/chacha20.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Returns 32 zero bits, then a frame's number in 64 bits, lowest byte first. */
        [[nodiscard]] inline CipherNonce nonce_of_frame(std::uint64_t number) noexcept
        {
            constexpr std::size_t number_offset = 4;
            CipherNonce nonce{};
            for (std::size_t index = 0; index < sizeof(number); ++index)
                nonce[number_offset + index] = static_cast<std::uint8_t>(number >> (8 * index));
            return nonce;
        }
    } // namespace Distributed
} // namespace SushiRuntime
