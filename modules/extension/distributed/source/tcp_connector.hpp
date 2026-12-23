/**************************************************************************/
/* tcp_connector.hpp                                                      */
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
 * @file tcp_connector.hpp
 * @brief Declares TCPConnector, the ConnectionOpener of a worker.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <chrono>
#include <cstdint>
#include <optional>
#include <string>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/distributed/tcp_transport.hpp>

#include "connection_opener.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        class ConnectSchedule;
        class PeerTable;
        class UnprovedLink;
        struct LinkProgress;

        /**
         * @brief Keeps one proved connection to a master, and tries again when it has none.
         *
         * A ConnectSchedule says how long each wait is and when to give up; the end is
         * on_connect_abandoned(), made through the table.
         */
        class TCPConnector final : public ConnectionOpener
        {
            public:
                /** @brief Builds a connector for a table that outlives it. */
                TCPConnector(Endpoint master, TCPWorkerOptions options, PeerTable& peers);

                TCPConnector(const TCPConnector&) = delete;
                TCPConnector& operator=(const TCPConnector&) = delete;
                TCPConnector(TCPConnector&&) = delete;
                TCPConnector& operator=(TCPConnector&&) = delete;

                /** @brief Checks the options and that the master has a host and a port. */
                [[nodiscard]] OpeningResult open() override;

                /** @brief Connects, waits for the loss and connects again, until shut or over. */
                void run() override;

                /** @brief Does nothing: open() takes nothing. */
                void close() noexcept override;

            private:
                /** @brief Names a wait before the next attempt; nothing when there is none. */
                using NextWait = std::optional<std::chrono::milliseconds>;

                /**
                 * @brief Makes one attempt and stays with its connection until that has ended.
                 * @return The wait before the next attempt; nothing when shut or given up.
                 */
                [[nodiscard]] NextWait attempt(ConnectSchedule& schedule);

                /** @brief Runs a handshake until it is over; it stays Open when shut. */
                [[nodiscard]] LinkProgress prove(UnprovedLink& link) const;

                /** @brief Logs an attempt that found no master; returns the next wait. */
                [[nodiscard]] NextWait after_no_answer(const std::string& cause,
                                                       ConnectSchedule& schedule);

                /** @brief Reports a handshake that failed; returns the next wait. */
                [[nodiscard]] NextWait after_refusal(const PeerRefusal& refusal,
                                                     ConnectSchedule& schedule);

                /** @brief Returns the wait after a loss. */
                [[nodiscard]] NextWait after_loss(ConnectSchedule& schedule);

                /** @brief Reports that no attempt follows. */
                void give_up(const std::string& cause);

                /// @brief The master to connect to; resolved again on every attempt.
                Endpoint master_;

                /// @brief The secret and the limits of an attempt and of the waits.
                TCPWorkerOptions options_;

                /// @brief Takes the connection.
                PeerTable& peers_;

                /// @brief Times the schedule and the handshakes.
                SteadyClock clock_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
