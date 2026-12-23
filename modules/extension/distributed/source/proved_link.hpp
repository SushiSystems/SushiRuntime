/**************************************************************************/
/* proved_link.hpp                                                        */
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
 * @file proved_link.hpp
 * @brief Declares ProvedLink, a connection whose other end holds the cluster's secret.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <optional>

#include <SushiRuntime/link_security/link_handshake.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds what a peer's connection is built from once its handshake is over. */
        struct ProvedLink
        {
            /** @brief Holds the connected socket; no byte after the handshake was read. */
            Socket socket;

            /** @brief Names the other end. */
            PeerDescription info;

            /** @brief Holds the key of each direction; nothing when the secret is empty. */
            std::optional<DirectionKeys> keys;
        };
    } // namespace Distributed
} // namespace SushiRuntime
