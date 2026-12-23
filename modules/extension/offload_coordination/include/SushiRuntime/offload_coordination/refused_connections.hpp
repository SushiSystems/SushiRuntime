/**************************************************************************/
/* refused_connections.hpp                                                */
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
 * @file refused_connections.hpp
 * @brief Declares RefusedConnections, which counts and logs connections that proved nothing.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    class Clock;

    namespace Distributed
    {
        /** @brief Holds how many connections were refused, by the cause a caller asks about. */
        struct RefusedConnectionStatistics
        {
            std::uint64_t wrong_proof = 0;   /**< Their other end holds another secret. */
            std::uint64_t other_version = 0; /**< Their other end speaks another version. */
        };

        /**
         * @brief Counts the connections that never became a peer and logs why.
         *
         * Anyone who reaches the port can make refusals, so each cause writes one line in ten
         * seconds at most, with the number of refusals it leaves out. It owns one mutex, which
         * guards the spacing; any thread may call it.
         */
        class SUSHIRUNTIME_API RefusedConnections final
        {
            public:
                /** @brief Starts with nothing counted; @p clock outlives this object. */
                explicit RefusedConnections(const Clock& clock) noexcept;

                RefusedConnections(const RefusedConnections&) = delete;
                RefusedConnections& operator=(const RefusedConnections&) = delete;
                RefusedConnections(RefusedConnections&&) = delete;
                RefusedConnections& operator=(RefusedConnections&&) = delete;

                /** @brief Counts a refusal and logs it unless its cause wrote a line just now. */
                void record(const PeerRefusal& refusal);

                /** @brief Returns the counters; reads atomics and takes no lock. */
                [[nodiscard]] RefusedConnectionStatistics statistics() const noexcept;

            private:
                /** @brief Holds when a cause last wrote a line and what it left out since. */
                struct Spacing
                {
                    std::optional<std::uint64_t> logged_ns; /**< When; nothing before the first. */
                    std::uint64_t left_out = 0;             /**< Refusals without a line since. */
                };

                /** @brief Counts the causes a refusal has. */
                static constexpr std::size_t K_CAUSES =
                    static_cast<std::size_t>(PeerRefusalCause::NoKey) + 1;

                /**
                 * @brief Returns how many refusals a line due now leaves out, or nothing when no
                 *        line is due.
                 */
                [[nodiscard]] std::optional<std::uint64_t> take_line(PeerRefusalCause cause);

                /// @brief Read for the time between two lines.
                const Clock& clock_;

                /// @brief Guards the spacing.
                std::mutex mutex_;

                /// @brief The spacing of each cause, by its value.
                std::array<Spacing, K_CAUSES> spacing_{};

                /// @brief Connections whose other end holds another secret.
                std::atomic<std::uint64_t> wrong_proof_{0};

                /// @brief Connections whose other end speaks another version.
                std::atomic<std::uint64_t> other_version_{0};
        };
    } // namespace Distributed
} // namespace SushiRuntime
