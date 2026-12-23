/**************************************************************************/
/* master_connection.cpp                                                  */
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
 * @file master_connection.cpp
 * @brief Defines MasterConnection.
 * @author Mustafa Garip
 * @see modules/extension/master_link/README.md
 */

#include <SushiRuntime/master_link/master_connection.hpp>

#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        void MasterConnection::open(PeerID peer, std::string endpoint)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            peer_ = peer;
            endpoint_ = std::move(endpoint);
        }

        void MasterConnection::close(PeerID peer) noexcept
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (peer_ == peer)
                    peer_ = PeerID{};
            }
            closed_.notify_all();
        }

        std::string MasterConnection::endpoint_of(PeerID peer) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (peer_ == peer && !endpoint_.empty())
                return endpoint_;
            return "(peer " + std::to_string(peer.value) + ")";
        }

        bool MasterConnection::wait_until_closed(PeerID peer, std::chrono::milliseconds timeout)
        {
            std::unique_lock<std::mutex> lock(mutex_);
            return closed_.wait_for(lock, timeout, [this, peer] { return peer_ != peer; });
        }
    } // namespace Distributed
} // namespace SushiRuntime
