/**************************************************************************/
/* master_search.hpp                                                      */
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
 * @file master_search.hpp
 * @brief Declares MasterSearch, which keeps a worker's endpoint connected to its fabric's master.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#pragma once

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>

#include <SushiRuntime/frame_transport/connect_schedule.hpp>

#include <SushiRuntime/in_process_transport/in_process_transport.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class EndpointRegistry;
        class FrameFaults;
        class InProcessEndpoint;

        /**
         * @brief Connects a worker's endpoint, and again after each loss, on a ConnectSchedule.
         *
         * The endpoint's pump is its only caller, at the end of each round. The end of the search
         * is on_connect_abandoned().
         */
        class MasterSearch final
        {
            public:
                /**
                 * @brief Builds a search that begins with the first keep_connected().
                 * @param endpoint The worker's endpoint, which outlives the search.
                 */
                MasterSearch(std::shared_ptr<const EndpointRegistry> registry,
                             std::shared_ptr<const FrameFaults> faults,
                             InProcessEndpoint& endpoint, std::size_t worker_index,
                             const InProcessWorkerOptions& options);

                MasterSearch(const MasterSearch&) = delete;
                MasterSearch& operator=(const MasterSearch&) = delete;
                MasterSearch(MasterSearch&&) = delete;
                MasterSearch& operator=(MasterSearch&&) = delete;

                /** @brief Makes the attempt that is due, when the endpoint has no connection. */
                void keep_connected();

            private:
                /** @brief Connects to the master; false when none is open or the link is cut. */
                [[nodiscard]] bool reach_master();

                /** @brief Plans the next attempt after a connection ended. */
                void plan_after_loss();

                /** @brief Asks for a round after a wait, or ends the search with its cause. */
                void plan(const std::optional<std::chrono::milliseconds>& wait,
                          const std::string& cause);

                /// @brief Knows the master's endpoint.
                const std::shared_ptr<const EndpointRegistry> registry_;

                /// @brief Knows whether the worker's link is cut.
                const std::shared_ptr<const FrameFaults> faults_;

                /// @brief The worker's endpoint.
                InProcessEndpoint& endpoint_;

                /// @brief The fabric's index of the worker.
                const std::size_t worker_index_;

                /// @brief The limits of the schedule.
                const ConnectScheduleOptions limits_;

                /// @brief Says how long to wait; begins with the first keep_connected().
                std::optional<ConnectSchedule> schedule_;

                /// @brief When the next attempt is due, in the endpoint's time.
                std::uint64_t next_attempt_ns_ = 0;

                /// @brief Set while the last attempt's connection was seen open.
                bool is_connected_ = false;

                /// @brief Set once on_connect_abandoned() was made.
                bool is_over_ = false;
        };
    } // namespace Distributed
} // namespace SushiRuntime
