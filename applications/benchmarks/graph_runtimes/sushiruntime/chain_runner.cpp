/**************************************************************************/
/* chain_runner.cpp                                                       */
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
 * @file chain_runner.cpp
 * @brief Runs the chain workload, W1, on SushiRuntime.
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
        /** @brief Replays a chain of N single-item kernels over one array of N + 1 counters. */
        class ChainRunner final : public WorkloadRunner
        {
            public:
                /** @brief Places the counters and records the chain. */
                explicit ChainRunner(const RowSetup& setup)
                    : session_(setup.path, setup.memory, setup.device, setup.replay),
                      shape_(setup.shape),
                      workload_(setup.workload)
                {
                    const std::size_t nodes = workload_.size;
                    std::optional<SushiRuntime::Buffer<std::int32_t>> values =
                        session_.filled_buffer(std::vector<std::int32_t>(nodes + 1, 0));
                    if (!values)
                        return;
                    values_ = std::move(*values);
                    record_chain(session_.graph(), values_, nodes, K_CHAIN_INCREMENT);
                }

                SampleStatus run_sample() override
                {
                    return session_.run(shape_, workload_.steps);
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
                GraphSession session_;                         /**< The runtime and its graph. */
                CallShape shape_;                              /**< How a sample runs. */
                WorkloadShape workload_;                       /**< N and the steps. */
                SushiRuntime::Buffer<std::int32_t> values_;    /**< The N + 1 counters. */
        };
    } // namespace

    std::unique_ptr<WorkloadRunner> make_chain_runner(const RowSetup& setup)
    {
        return std::make_unique<ChainRunner>(setup);
    }
} // namespace GraphRuntimes
