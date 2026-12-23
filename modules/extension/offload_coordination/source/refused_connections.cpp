/**************************************************************************/
/* refused_connections.cpp                                                */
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
 * @file refused_connections.cpp
 * @brief Defines RefusedConnections: the two counters and the spacing of the lines.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/refused_connections.hpp>

#include <chrono>
#include <string>
#include <utility>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/wire/departure_words.hpp>

#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Holds the time between two lines of one cause. */
            constexpr std::chrono::nanoseconds K_LINE_SPACING = std::chrono::seconds(10);
        } // namespace

        RefusedConnections::RefusedConnections(const Clock& clock) noexcept : clock_(clock)
        {

        }

        void RefusedConnections::record(const PeerRefusal& refusal)
        {
            if (refusal.cause == PeerRefusalCause::WrongProof)
                wrong_proof_.fetch_add(1, std::memory_order_relaxed);
            if (refusal.cause == PeerRefusalCause::VersionMismatch)
                other_version_.fetch_add(1, std::memory_order_relaxed);

            const std::optional<std::uint64_t> left_out = take_line(refusal.cause);
            if (!left_out.has_value())
                return;

            const std::string detail = refusal.text.empty() ? "" : " (" + refusal.text + ")";
            SR_LOG_WARN(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                        "refused a connection from {}: {}{}; {} more of this cause since its "
                        "last line",
                        refusal.endpoint, Wire::refusal_cause_words(refusal.cause), detail,
                        *left_out);
        }

        RefusedConnectionStatistics RefusedConnections::statistics() const noexcept
        {
            RefusedConnectionStatistics snapshot;
            snapshot.wrong_proof = wrong_proof_.load(std::memory_order_relaxed);
            snapshot.other_version = other_version_.load(std::memory_order_relaxed);
            return snapshot;
        }

        std::optional<std::uint64_t> RefusedConnections::take_line(PeerRefusalCause cause)
        {
            const std::uint64_t now_ns = clock_.now_ns();
            const std::lock_guard<std::mutex> lock(mutex_);
            Spacing& spacing = spacing_[static_cast<std::size_t>(cause)];
            if (spacing.logged_ns.has_value() &&
                std::chrono::nanoseconds(now_ns - *spacing.logged_ns) < K_LINE_SPACING)
            {
                ++spacing.left_out;
                return std::nullopt;
            }

            spacing.logged_ns = now_ns;
            return std::exchange(spacing.left_out, 0);
        }
    } // namespace Distributed
} // namespace SushiRuntime
