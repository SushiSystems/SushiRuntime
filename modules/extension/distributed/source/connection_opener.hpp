/**************************************************************************/
/* connection_opener.hpp                                                  */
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
 * @file connection_opener.hpp
 * @brief Declares ConnectionOpener, the way one side of a TCP session gets its connections.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <optional>

#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds how ConnectionOpener::open() ended. */
        struct OpeningResult
        {
            /** @brief Holds Ok, or the refusal, after which nothing is taken. */
            TransportResult result;

            /** @brief Holds the address the side listens on; nothing for one that listens nowhere. */
            std::optional<Endpoint> listening_on;
        };

        /**
         * @brief Puts the connections of one side of a session into the transport's peer table.
         *
         * TCPAcceptor listens and takes what arrives; TCPConnector goes to one master. TCPTransport
         * calls open(), then run() on a thread of its own, then close().
         */
        class ConnectionOpener
        {
            public:
                /** @brief Releases what open() took. */
                virtual ~ConnectionOpener() = default;

                /** @brief Checks the side's options and takes what run() needs. */
                [[nodiscard]] virtual OpeningResult open() = 0;

                /**
                 * @brief Opens proved connections until the table is shut or no more are due.
                 * @pre open() returned Ok.
                 */
                virtual void run() = 0;

                /**
                 * @brief Gives back what open() took; a second call does nothing.
                 * @pre No run() is in progress.
                 */
                virtual void close() noexcept = 0;

            protected:
                ConnectionOpener() = default;
                ConnectionOpener(const ConnectionOpener&) = default;
                ConnectionOpener& operator=(const ConnectionOpener&) = default;
                ConnectionOpener(ConnectionOpener&&) = default;
                ConnectionOpener& operator=(ConnectionOpener&&) = default;
        };
    } // namespace Distributed
} // namespace SushiRuntime
