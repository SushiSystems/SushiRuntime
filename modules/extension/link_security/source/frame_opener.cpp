/**************************************************************************/
/* frame_opener.cpp                                                       */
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
 * @file frame_opener.cpp
 * @brief Implements FrameOpener on ChaCha20-Poly1305.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#include <SushiRuntime/link_security/frame_opener.hpp>

#include <SushiRuntime/link_security/chacha20_poly1305.hpp>

#include "frame_nonce.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        FrameOpener::FrameOpener(const CipherKey& key) noexcept : key_(key)
        {

        }

        bool FrameOpener::open(span<const std::byte> header, span<std::byte> payload,
                               const CipherTag& tag) noexcept
        {
            return open_in_place(key_, nonce_of_frame(opened_frames_++), header, payload, tag);
        }
    } // namespace Distributed
} // namespace SushiRuntime
