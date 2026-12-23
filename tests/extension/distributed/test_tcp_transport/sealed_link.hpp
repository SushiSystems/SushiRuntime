/**************************************************************************/
/* sealed_link.hpp                                                        */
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
 * @file sealed_link.hpp
 * @brief Holds the secret that both ends of a link know in the tests of TCPTransport.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <array>
#include <chrono>
#include <cstdint>

#include <SushiRuntime/distributed/shared_secret.hpp>

namespace SushiRuntime::Distributed::Test
{
    /** @brief Returns the secret both ends of a sealed link know. */
    [[nodiscard]] inline SharedSecret link_secret()
    {
        constexpr std::array<std::uint8_t, SharedSecret::K_MINIMUM_BYTES> K_OCTETS{0x5a, 0x11};
        return SharedSecret::from_bytes({K_OCTETS.data(), K_OCTETS.size()}).value();
    }

    /**
     * @brief Returns the options of an end that holds the secret and gives a handshake 10 minutes.
     * @tparam Options TCPMasterOptions or TCPWorkerOptions.
     */
    template <typename Options>
    [[nodiscard]] Options sealed_options()
    {
        Options options;
        options.secret = link_secret();
        options.handshake_timeout = std::chrono::minutes(10);
        return options;
    }
} // namespace SushiRuntime::Distributed::Test
