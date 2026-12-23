/**************************************************************************/
/* master_connection.hpp                                                  */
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
 * @file master_connection.hpp
 * @brief Declares MasterConnection, the record of the connection a worker has to its master.
 * @author Mustafa Garip
 * @see modules/extension/master_link/README.md
 */

#pragma once

#include <chrono>
#include <condition_variable>
#include <mutex>
#include <string>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Remembers which connection to the master is open and where it leads.
         *
         * A worker has one connection at a time; opening one forgets the one before. It owns one
         * mutex and calls nothing under it; any thread may call it.
         */
        class SUSHIRUNTIME_API MasterConnection final
        {
            public:
                /** @brief Records the connection that has just opened. */
                void open(PeerID peer, std::string endpoint);

                /** @brief Forgets a connection that ended; another one stays open. */
                void close(PeerID peer) noexcept;

                /** @brief Returns an open connection's address, or its number once it ended. */
                [[nodiscard]] std::string endpoint_of(PeerID peer) const;

                /**
                 * @brief Blocks until a connection has ended, or the timeout.
                 * @return False when the timeout passed first.
                 */
                [[nodiscard]] bool wait_until_closed(PeerID peer,
                                                     std::chrono::milliseconds timeout);

            private:
                /// @brief Guards the two members below.
                mutable std::mutex mutex_;

                /// @brief Wakes wait_until_closed().
                std::condition_variable closed_;

                /// @brief The connection that is open; 0 for none.
                PeerID peer_;

                /// @brief The master's address and port on that connection.
                std::string endpoint_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
