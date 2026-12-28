/**************************************************************************/
/* probed_replay_costs.hpp                                                */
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
 * @file probed_replay_costs.hpp
 * @brief Declares ProbedReplayCosts, replay costs measured once per device by a probe.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
 */

#pragma once

#include <mutex>
#include <optional>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/execution/replay_cost_source.hpp>
#include <SushiRuntime/execution/replay_costs.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Measures a device's replay costs the first time a plan on it asks, by replaying
         *        small recordings that differ in their nodes, edges, roots or sinks alone, and
         *        keeps them for the context's lifetime.
         * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
         */
        class ProbedReplayCosts final : public ReplayCostSource
        {
            public:
                /** @brief Builds a source that records its probes' zones into @p collector. */
                explicit ProbedReplayCosts(Profile::Collector& collector) noexcept;

                /**
                 * @brief Returns the costs of @p queue's device, probing them the first time; nothing
                 *        when the probe failed, which is not tried again.
                 */
                [[nodiscard]] std::optional<ReplayCosts> costs_on(sycl::queue& queue) override;

            private:
                /** @brief Holds what the probe found on one device. */
                struct Probed
                {
                    sycl::device device;              /**< The device probed. */
                    std::optional<ReplayCosts> costs; /**< Its costs, or nothing when the probe failed. */
                };

                Profile::Collector& collector_; /**< Records each probe's zone. */
                std::mutex mutex_;              /**< Guards probed_; a probe runs under it. */
                std::vector<Probed> probed_;    /**< One entry per device probed. */
        };

    } // namespace Execution
} // namespace SushiRuntime
