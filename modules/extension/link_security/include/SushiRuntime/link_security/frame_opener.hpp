/**************************************************************************/
/* frame_opener.hpp                                                       */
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
 * @file frame_opener.hpp
 * @brief Declares FrameOpener, which checks and decrypts the frames one end of a link receives.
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
         * @brief Opens the frames a FrameSealer sealed, in the order it sealed them.
         *
         * A frame that was changed, repeated or moved on its way fails, and so does the one
         * behind a dropped frame. The reader ends the connection at the first failure.
         */
        class SUSHIRUNTIME_API FrameOpener final
        {
            public:
                /** @brief Starts at the first frame under the key of the other end's sealer. */
                explicit FrameOpener(const CipherKey& key) noexcept;

                /**
                 * @brief Checks the next frame and decrypts its payload in place.
                 * @return False, with the payload still encrypted, when the tag does not match.
                 */
                [[nodiscard]] bool open(span<const std::byte> header, span<std::byte> payload,
                                        const CipherTag& tag) noexcept;

            private:
                /// @brief The key of this direction.
                CipherKey key_;

                /// @brief Counts the frames given to open() so far.
                std::uint64_t opened_frames_ = 0;
        };
    } // namespace Distributed
} // namespace SushiRuntime
