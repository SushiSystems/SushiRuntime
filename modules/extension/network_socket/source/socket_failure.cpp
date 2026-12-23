/**************************************************************************/
/* socket_failure.cpp                                                     */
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
 * @file socket_failure.cpp
 * @brief Defines the builders of each SocketResult that is not Ok.
 * @author Mustafa Garip
 * @see modules/extension/network_socket/README.md
 */

#include "socket_failure.hpp"

#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the status a caller sees for an outcome. */
            SocketStatus to_status(Detail::SystemOutcome outcome) noexcept
            {
                switch (outcome)
                {
                    case Detail::SystemOutcome::Done:     return SocketStatus::Ok;
                    case Detail::SystemOutcome::NotReady: return SocketStatus::Timeout;
                    case Detail::SystemOutcome::PeerGone: return SocketStatus::Closed;
                    case Detail::SystemOutcome::Failed:   return SocketStatus::Failed;
                }
                return SocketStatus::Failed;
            }
        } // namespace

        namespace Detail
        {
            SocketResult socket_failure(SocketStatus status, const char* operation, int os_error,
                                        std::string cause, std::string address)
            {
                SocketResult result;
                result.status = status;
                result.os_error = os_error;
                result.operation = operation;
                result.cause = std::move(cause);
                result.address = std::move(address);
                return result;
            }

            SocketResult socket_failure(const FailedCall& failed, std::string address)
            {
                return socket_failure(SocketStatus::Failed, failed.name, failed.os_error,
                                      describe_os_error(failed.os_error), std::move(address));
            }

            SocketResult socket_failure(const SystemStep& step, const char* operation,
                                        std::string address)
            {
                const SocketStatus status = to_status(step.outcome);
                return socket_failure(status, operation, step.os_error,
                                      step.os_error != 0 ? describe_os_error(step.os_error)
                                                         : to_text(status),
                                      std::move(address));
            }
        } // namespace Detail
    } // namespace Distributed
} // namespace SushiRuntime
