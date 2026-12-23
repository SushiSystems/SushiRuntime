/**************************************************************************/
/* handshake_terms.cpp                                                    */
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
 * @file handshake_terms.cpp
 * @brief Defines check_handshake_terms().
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#include "handshake_terms.hpp"

#include <algorithm>
#include <cctype>
#include <string>
#include <string_view>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Holds the shortest time a handshake may be given. */
            constexpr std::chrono::milliseconds K_SHORTEST_HANDSHAKE{1};

            /** @brief Returns whether a host is in 127.0.0.0/8, ::1 or localhost. */
            bool is_loopback(std::string_view host)
            {
                std::string lowered(host);
                std::transform(lowered.begin(), lowered.end(), lowered.begin(),
                               [](unsigned char letter)
                               {
                                   return static_cast<char>(std::tolower(letter));
                               });
                const bool is_dotted_quad =
                    std::count(lowered.begin(), lowered.end(), '.') == 3 &&
                    lowered.find_first_not_of("0123456789.") == std::string::npos;
                return lowered == "localhost" || lowered == "::1" ||
                       (is_dotted_quad && lowered.compare(0, 4, "127.") == 0);
            }
        } // namespace

        TransportResult check_handshake_terms(const Endpoint& address, const SharedSecret& secret,
                                              std::chrono::milliseconds limit)
        {
            if (secret.empty() && !is_loopback(address.host))
                return TransportResult{TransportStatus::SecretMissing,
                                       "the secret is empty and '" + address.to_string() +
                                           "' is no loopback address; give both sides one secret"};
            if (limit < K_SHORTEST_HANDSHAKE)
                return TransportResult{TransportStatus::InvalidArgument,
                                       "handshake_timeout is " + std::to_string(limit.count()) +
                                           " ms; the smallest value allowed is " +
                                           std::to_string(K_SHORTEST_HANDSHAKE.count()) + " ms"};
            return TransportResult();
        }
    } // namespace Distributed
} // namespace SushiRuntime
