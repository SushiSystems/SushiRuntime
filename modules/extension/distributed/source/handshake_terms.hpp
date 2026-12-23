/**************************************************************************/
/* handshake_terms.hpp                                                    */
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
 * @file handshake_terms.hpp
 * @brief Declares check_handshake_terms(), which both sides of a TCP session ask first.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#pragma once

#include <chrono>

#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/distributed/shared_secret.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Refuses terms under which a handshake proves nothing or has no time to end.
         * @param address The address a master binds or a worker goes to; it has a host.
         * @param limit The time a new connection has to prove the secret.
         * @return SecretMissing for an empty secret on an address other machines can reach,
         *         InvalidArgument for a limit under 1 ms, otherwise Ok.
         */
        [[nodiscard]] TransportResult check_handshake_terms(const Endpoint& address,
                                                            const SharedSecret& secret,
                                                            std::chrono::milliseconds limit);
    } // namespace Distributed
} // namespace SushiRuntime
