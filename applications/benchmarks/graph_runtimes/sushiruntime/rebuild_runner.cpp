/**************************************************************************/
/* rebuild_runner.cpp                                                     */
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
 * @file rebuild_runner.cpp
 * @brief Runs the rebuild workload, W4, on SushiRuntime.
 * @author Mustafa Garip
 */

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <SushiRuntime/api/data/buffer.hpp>

#include "chain_recording.hpp"
#include "graph_session.hpp"
#include "workload_oracles.hpp"
#include "workload_runners.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /**
         * @brief Clears the graph, records the chain of W1 again and runs it once, every
         *        iteration; the rebuild variant renames the last rule, so the plan is built.
         */
        class RebuildRunner final : public WorkloadRunner
        {
            public:
                /** @brief Places the counters. */
                RebuildRunner(const RowSetup& setup, RebuildVariant variant)
                    : session_(setup.path, setup.memory, setup.device, setup.replay),
                      workload_(setup.workload),
                      variant_(variant)
                {
                    std::optional<SushiRuntime::Buffer<std::int32_t>> values =
                        session_.filled_buffer(std::vector<std::int32_t>(workload_.size + 1, 0));
                    if (values)
                        values_ = std::move(*values);
                }

                SampleStatus run_sample() override
                {
                    for (std::size_t i = 0; i < workload_.steps; ++i)
                    {
                        // A failed setup or run leaves no graph to record on.
                        if (!session_.is_ready())
                            return SampleStatus::Failed;
                        SushiRuntime::Graph& graph = session_.graph();
                        graph.clear();
                        increment_ = chain_increment(variant_, iteration_);
                        record_chain(graph, values_, workload_.size, increment_);
                        if (variant_ == RebuildVariant::Rebuild)
                            graph.name(iteration_ % 2 == 0 ? "even" : "odd");
                        ++iteration_;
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
                RebuildVariant variant_;                    /**< Whether the plan may be kept. */
                SushiRuntime::Buffer<std::int32_t> values_; /**< The N + 1 counters. */
                std::size_t iteration_ = 0;                 /**< Iterations run so far. */
                /** @brief What the last one's kernels add. */
                std::int32_t increment_ = K_CHAIN_INCREMENT;
        };
    } // namespace

    std::unique_ptr<WorkloadRunner> make_rebuild_runner(const RowSetup& setup,
                                                        RebuildVariant variant)
    {
        return std::make_unique<RebuildRunner>(setup, variant);
    }
} // namespace GraphRuntimes
