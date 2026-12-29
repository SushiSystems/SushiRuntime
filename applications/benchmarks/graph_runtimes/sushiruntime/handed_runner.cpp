/**************************************************************************/
/* handed_runner.cpp                                                      */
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
 * @file handed_runner.cpp
 * @brief Runs the rebuild workload's handed variant, whose first kernel hands the others the
 *        values they add, on SushiRuntime.
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/core/span.hpp>

#include "chain_recording.hpp"
#include "graph_session.hpp"
#include "workload_oracles.hpp"
#include "workload_runners.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /**
         * @brief Writes the iteration's values to host memory, clears the graph, records the
         *        chain that is handed them and runs it once, every iteration.
         */
        class HandedRunner final : public WorkloadRunner
        {
            public:
                /** @brief Places the counters, the values the host writes and the kernels' copy. */
                explicit HandedRunner(const RowSetup& setup)
                    : session_(setup.path, setup.memory, setup.device, setup.replay),
                      workload_(setup.workload)
                {
                    const std::vector<std::int32_t> zeros(workload_.size, 0);
                    std::optional<SushiRuntime::Buffer<std::int32_t>> values =
                        session_.filled_buffer(std::vector<std::int32_t>(workload_.size + 1, 0));
                    std::optional<SushiRuntime::Buffer<std::int32_t>> given =
                        session_.filled_buffer_in(SushiRuntime::Residency::Host, zeros);
                    std::optional<SushiRuntime::Buffer<std::int32_t>> handed =
                        session_.filled_buffer(zeros);
                    if (!values || !given || !handed)
                        return;
                    values_ = std::move(*values);
                    given_ = std::move(*given);
                    handed_ = std::move(*handed);
                }

                SampleStatus run_sample() override
                {
                    for (std::size_t i = 0; i < workload_.steps; ++i)
                    {
                        // A failed setup or run leaves no graph to record on.
                        if (!session_.is_ready())
                            return SampleStatus::Failed;
                        increment_ = chain_increment(RebuildVariant::Handed, iteration_);
                        ++iteration_;
                        const SushiRuntime::span<std::int32_t> given = given_.host();
                        std::fill(given.begin(), given.end(), increment_);
                        SushiRuntime::Graph& graph = session_.graph();
                        graph.clear();
                        record_handed_chain(graph, values_, given_, handed_, workload_.size);
                        if (session_.run(CallShape::Each, 1) != SampleStatus::Completed)
                            return SampleStatus::Failed;
                    }
                    return SampleStatus::Completed;
                }

                std::optional<double> timed_micros() const override
                {
                    return std::nullopt;
                }

                bool output_is_expected() override
                {
                    const std::size_t nodes = workload_.size;
                    const std::optional<std::vector<std::int32_t>> tail =
                        session_.read_back(values_, {nodes, 1});
                    return tail && (*tail)[0] == expected_chain_tail(nodes, increment_);
                }

                std::string ran_path() const override
                {
                    return session_.ran_path();
                }

                RecordingFacts recording() const override
                {
                    return session_.recording();
                }

                std::string failure() const override
                {
                    return session_.failure();
                }

            private:
                GraphSession session_;                      /**< The runtime and its graph. */
                WorkloadShape workload_;                    /**< N and the iterations. */
                SushiRuntime::Buffer<std::int32_t> values_; /**< The N + 1 counters. */
                SushiRuntime::Buffer<std::int32_t> given_;  /**< The increments the host writes. */
                SushiRuntime::Buffer<std::int32_t> handed_; /**< The increments the chain reads. */
                std::size_t iteration_ = 0;                 /**< Iterations run so far. */
                /** @brief What the last one's kernels added. */
                std::int32_t increment_ = K_CHAIN_INCREMENT;
        };
    } // namespace

    std::unique_ptr<WorkloadRunner> make_handed_runner(const RowSetup& setup)
    {
        return std::make_unique<HandedRunner>(setup);
    }
} // namespace GraphRuntimes
