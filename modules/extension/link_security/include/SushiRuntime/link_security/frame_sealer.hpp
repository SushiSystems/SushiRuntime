/**************************************************************************/
/* frame_sealer.hpp                                                       */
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
 * @file frame_sealer.hpp
 * @brief Declares FrameSealer, which encrypts and signs the frames one end of a link sends.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>

#include <SushiRuntime/link_security/chacha20.hpp>
#include <SushiRuntime/link_security/poly1305.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Seals the frames one end sends, in the order it sends them.
         *
         * Each frame is sealed under its number in that order, which is never sent.
         */
        class SUSHIRUNTIME_API FrameSealer final
        {
            public:
                /** @brief Starts at the first frame under a key no other sealer uses. */
                explicit FrameSealer(const CipherKey& key) noexcept;

                /**
                 * @brief Encrypts the payload of the next frame in place.
                 * @param header The frame's header, which stays readable and is signed.
                 * @return The tag that travels behind the payload.
                 */
                [[nodiscard]] CipherTag seal(span<const std::byte> header,
                                             span<std::byte> payload) noexcept;

            private:
                /// @brief The key of this direction.
                CipherKey key_;

                /// @brief Counts the frames sealed so far.
                std::uint64_t sealed_frames_ = 0;
        };
    } // namespace Distributed
} // namespace SushiRuntime
