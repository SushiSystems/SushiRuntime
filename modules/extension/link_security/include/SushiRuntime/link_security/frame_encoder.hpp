/**************************************************************************/
/* frame_encoder.hpp                                                      */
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
 * @file frame_encoder.hpp
 * @brief Declares FrameEncoder, the form in which one end of a connection sends its frames.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <cstddef>
#include <optional>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/link_security/frame_sealer.hpp>
#include <SushiRuntime/link_security/link_handshake.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Turns frames into the bytes one end of a connection sends.
         *
         * A connection with keys sends every frame sealed; one without sends it as it is.
         */
        class SUSHIRUNTIME_API FrameEncoder final
        {
            public:
                /**
                 * @brief Starts at the first frame after the handshake.
                 * @param keys What the handshake gave this end; nothing with an empty secret.
                 */
                explicit FrameEncoder(const std::optional<DirectionKeys>& keys);

                /**
                 * @brief Writes the header of the next frame and seals the payload in place.
                 * @param frame Its payload, at most 1 MiB, grows by the tag when it is sealed.
                 * @param header Receives the 12 bytes to send before the payload.
                 */
                void encode(OutboundFrame& frame, std::vector<std::byte>& header);

            private:
                /// @brief Seals the frames; nothing on a connection without keys.
                std::optional<FrameSealer> sealer_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
