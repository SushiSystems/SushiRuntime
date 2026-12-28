/**************************************************************************/
/* record_runner.cpp                                                      */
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
 * @file record_runner.cpp
 * @brief Runs the rebuild workload's record variant, W4 on the replay, on SushiRuntime.
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/core/result.hpp>

#include "chain_recording.hpp"
#include "graph_session.hpp"
#include "workload_oracles.hpp"
#include "workload_runners.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Names the clock every part of a record sample is read on. */
        using SampleClock = std::chrono::steady_clock;

        /** @brief Returns the microseconds from @p start to @p end. */
        double micros_between(SampleClock::time_point start, SampleClock::time_point end)
        {
            return std::chrono::duration<double, std::micro>(end - start).count();
        }

        /**
         * @brief Builds and compiles W1's chain as a new plan every iteration, untimed, then times
         *        its first replayed step, which records and finalizes it, less its second.
         */
        class RecordRunner final : public WorkloadRunner
        {
            public:
                /** @brief Places the counters. */
                explicit RecordRunner(const RowSetup& setup)
                    : session_(setup.path, setup.memory, setup.device, setup.replay),
                      workload_(setup.workload)
                {
                    std::optional<SushiRuntime::Buffer<std::int32_t>> values =
                        session_.filled_buffer(std::vector<std::int32_t>(workload_.size + 1, 0));
                    if (values)
                        values_ = std::move(*values);
                }

                SampleStatus run_sample() override
                {
                    timed_ = 0.0;
                    for (std::size_t i = 0; i < workload_.steps; ++i)
                    {
                        if (!compile_new_plan())
                            return SampleStatus::Failed;
                        const SampleClock::time_point start = SampleClock::now();
                        if (session_.run(CallShape::Each, 1) != SampleStatus::Completed)
                            return SampleStatus::Failed;
                        const SampleClock::time_point recorded = SampleClock::now();
                        if (session_.run(CallShape::Each, 1) != SampleStatus::Completed)
                            return SampleStatus::Failed;
                        const SampleClock::time_point replayed = SampleClock::now();
                        timed_ += micros_between(start, recorded) -
                                  micros_between(recorded, replayed);
                    }
                    return SampleStatus::Completed;
                }

                std::optional<double> timed_micros() const override
                {
                    return timed_;
                }

                bool output_is_expected() override
                {
                    const std::size_t nodes = workload_.size;
                    const std::optional<std::vector<std::int32_t>> tail =
                        session_.read_back(values_, {nodes, 1});
                    return tail && (*tail)[0] == expected_chain_tail(nodes, K_CHAIN_INCREMENT);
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
                /**
                 * @brief Records the chain under a name the last plan did not have and compiles it.
                 * @return False when the session holds no graph or the compile failed.
                 */
                bool compile_new_plan()
                {
                    // A failed setup or run leaves no graph to record on.
                    if (!session_.is_ready())
                        return false;
                    SushiRuntime::Graph& graph = session_.graph();
                    graph.clear();
                    record_chain(graph, values_, workload_.size, K_CHAIN_INCREMENT);
                    graph.name(iteration_ % 2 == 0 ? "even" : "odd");
                    ++iteration_;
                    const SushiRuntime::Result<void> compiled = graph.compile();
                    if (compiled)
                        return true;
                    session_.fail(compiled.error().message);
                    return false;
                }

                GraphSession session_;                      /**< The runtime and its graph. */
                WorkloadShape workload_;                    /**< N and the iterations. */
                SushiRuntime::Buffer<std::int32_t> values_; /**< The N + 1 counters. */
                std::size_t iteration_ = 0;                 /**< Iterations run so far. */
                double timed_ = 0.0;                        /**< The last sample's timed us. */
        };
    } // namespace

    std::unique_ptr<WorkloadRunner> make_record_runner(const RowSetup& setup)
    {
        return std::make_unique<RecordRunner>(setup);
    }
} // namespace GraphRuntimes
