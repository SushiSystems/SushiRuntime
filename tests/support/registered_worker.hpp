/**************************************************************************/
/* registered_worker.hpp                                                  */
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
 * @file registered_worker.hpp
 * @brief Declares register_worker(), which connects a peer to a WorkerDirectory and registers it.
 * @see tests/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <chrono>
#include <string>
#include <utility>

#include <gtest/gtest.h>

#include <SushiRuntime/offload_coordination/worker_directory.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

namespace TestSupport
{
    /** @brief Connects a peer from the endpoint "test:<id>" and makes it a worker that takes tasks. */
    inline void register_worker(SushiRuntime::Distributed::WorkerDirectory& directory,
                                SushiRuntime::Distributed::PeerID peer,
                                SushiRuntime::Distributed::Wire::WorkerRegistration registration,
                                std::chrono::steady_clock::time_point now)
    {
        directory.add_peer(peer, "test:" + std::to_string(peer.value), now);
        ASSERT_TRUE(directory.register_worker(peer, std::move(registration), now));
        directory.open_worker(peer);
    }
} // namespace TestSupport
