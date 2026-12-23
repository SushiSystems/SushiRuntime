/**************************************************************************/
/* transport_lifecycle.hpp                                                */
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
 * @file transport_lifecycle.hpp
 * @brief Declares TransportLifecycle, the one start and the one stop of a transport.
 * @author Mustafa Garip
 * @see modules/extension/transport/README.md
 */

#pragma once

#include <atomic>
#include <cstdint>
#include <functional>
#include <mutex>
#include <string>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Decides whether a transport may start, stop and take frames.
         *
         * A transport holds one and hands it what its own start and stop do. Starts and stops run
         * one at a time; is_running() takes no lock.
         */
        class SUSHIRUNTIME_API TransportLifecycle final
        {
            public:
                /** @brief Opens what a transport needs and says how that went. */
                using Opening = std::function<TransportResult()>;

                /** @brief Closes what an Opening opened. */
                using Closing = std::function<void()>;

                /**
                 * @brief Stands before the start.
                 * @param transport_name Begins each refusal, such as "the TCP transport".
                 */
                explicit TransportLifecycle(std::string transport_name);

                /**
                 * @brief Runs @p open on the first call.
                 *
                 * is_running() holds from before @p open, because an event it causes may send.
                 * @param open Gives back what it took when it does not return Ok.
                 * @return What @p open returned, AlreadyStarted after an earlier start, or Failed
                 *         after a stop.
                 */
                [[nodiscard]] TransportResult start(const Opening& open);

                /**
                 * @brief Runs @p close when the transport runs; does nothing otherwise.
                 *
                 * is_running() is false from before @p close. No start follows a stop.
                 * @param close Throws nothing.
                 */
                void stop(const Closing& close) noexcept;

                /** @brief Returns whether the transport takes frames. */
                [[nodiscard]] bool is_running() const noexcept;

            private:
                /** @brief Names where the transport is between its start and its stop. */
                enum class Phase : std::uint8_t
                {
                    Idle,    /**< No start and no stop has been called. */
                    Running, /**< The opening runs or has returned Ok. */
                    Stopped, /**< A stop has begun, or the opening was refused. */
                };

                /// @brief Begins each refusal.
                std::string transport_name_;

                /// @brief Serialises starts and stops.
                std::mutex mutex_;

                /// @brief Where the transport is.
                std::atomic<Phase> phase_{Phase::Idle};

                /// @brief Set by the first start, whatever its outcome.
                bool was_started_ = false;
        };
    } // namespace Distributed
} // namespace SushiRuntime
