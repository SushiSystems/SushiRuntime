/**************************************************************************/
/* fan_out_runner.cpp                                                     */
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
 * @file fan_out_runner.cpp
 * @brief Runs the fan-out workload, W2, on SushiRuntime.
 * @author Mustafa Garip
 */

#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>

#include "graph_session.hpp"
#include "workload_oracles.hpp"
#include "workload_runners.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /**
         * @brief Replays W single-item branches, each adding one to its own input element, into
         *        one single-item join that sums every branch.
         */
        class FanOutRunner final : public WorkloadRunner
        {
            public:
                /** @brief Places the input, the branch outputs and the sum, and records. */
                explicit FanOutRunner(const RowSetup& setup)
                    : session_(setup.path, setup.memory, setup.device, setup.replay),
                      shape_(setup.shape),
                      workload_(setup.workload)
                {
                    const std::size_t width = workload_.size;
                    std::vector<std::int32_t> inputs(width);
                    for (std::size_t i = 0; i < width; ++i)
                        inputs[i] = fan_out_input(i);
                    std::optional<SushiRuntime::Buffer<std::int32_t>> in =
                        session_.filled_buffer(inputs);
                    std::optional<SushiRuntime::Buffer<std::int32_t>> branches =
                        session_.filled_buffer(std::vector<std::int32_t>(width, 0));
                    std::optional<SushiRuntime::Buffer<std::int64_t>> sum =
                        session_.filled_buffer(std::vector<std::int64_t>(1, 0));
                    if (!in || !branches || !sum)
                        return;
                    in_ = std::move(*in);
                    branches_ = std::move(*branches);
                    sum_ = std::move(*sum);
                    record();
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
                    const std::optional<std::vector<std::int64_t>> sum =
                        session_.read_back(sum_, {0, 1});
                    return sum && (*sum)[0] == expected_fan_out_join(workload_.size);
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
                /** @brief Records the W branches and the join. */
                void record()
                {
                    SushiRuntime::Graph& graph = session_.graph();
                    const std::size_t width = workload_.size;
                    const std::int32_t* in = in_.data();
                    std::int32_t* branches = branches_.data();
                    for (std::size_t i = 0; i < width; ++i)
                        graph.add(std::size_t{1}, SushiRuntime::Reads(in_.region({i, 1})),
                                  SushiRuntime::Writes(branches_.region({i, 1})),
                                  [in, branches, i](std::size_t)
                                  { branches[i] = in[i] + 1; });

                    std::int64_t* sum = sum_.data();
                    graph.add(std::size_t{1}, SushiRuntime::Reads(branches_),
                              SushiRuntime::Writes(sum_),
                              [branches, sum, width](std::size_t)
                              {
                                  std::int64_t total = 0;
                                  for (std::size_t k = 0; k < width; ++k)
                                      total += branches[k];
                                  sum[0] = total;
                              });
                }

                GraphSession session_;                         /**< The runtime and its graph. */
                CallShape shape_;                              /**< How a sample runs. */
                WorkloadShape workload_;                       /**< W and the steps. */
                SushiRuntime::Buffer<std::int32_t> in_;        /**< The W inputs. */
                SushiRuntime::Buffer<std::int32_t> branches_;  /**< The W branch outputs. */
                SushiRuntime::Buffer<std::int64_t> sum_;       /**< The join's sum. */
        };
    } // namespace

    std::unique_ptr<WorkloadRunner> make_fan_out_runner(const RowSetup& setup)
    {
        return std::make_unique<FanOutRunner>(setup);
    }
} // namespace GraphRuntimes
