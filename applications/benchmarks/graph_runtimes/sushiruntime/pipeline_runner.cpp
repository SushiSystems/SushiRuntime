/**************************************************************************/
/* pipeline_runner.cpp                                                    */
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
 * @file pipeline_runner.cpp
 * @brief Runs the pipeline workload, W5, on SushiRuntime.
 * @author Mustafa Garip
 */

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
         * @brief Replays sixteen AXPY stages, out = alpha * x + in, the first reading a zero
         *        array and each later one the previous stage's output, ping-ponged over two.
         */
        class PipelineRunner final : public WorkloadRunner
        {
            public:
                /** @brief Places x, the zero input and the two stage arrays, and records. */
                explicit PipelineRunner(const RowSetup& setup)
                    : session_(setup.path, setup.memory, setup.device, setup.replay),
                      shape_(setup.shape),
                      workload_(setup.workload)
                {
                    const std::size_t n = workload_.size;
                    const std::vector<float> zeros(n, 0.0f);
                    std::optional<SushiRuntime::Buffer<float>> x =
                        session_.filled_buffer(std::vector<float>(n, K_PIPELINE_X));
                    std::optional<SushiRuntime::Buffer<float>> start =
                        session_.filled_buffer(zeros);
                    std::optional<SushiRuntime::Buffer<float>> even =
                        session_.filled_buffer(zeros);
                    std::optional<SushiRuntime::Buffer<float>> odd =
                        session_.filled_buffer(zeros);
                    if (!x || !start || !even || !odd)
                        return;
                    x_ = std::move(*x);
                    start_ = std::move(*start);
                    stages_[0] = std::move(*even);
                    stages_[1] = std::move(*odd);
                    for (std::size_t s = 0; s < K_PIPELINE_STAGES; ++s)
                        record_stage(s);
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
                    const SushiRuntime::Buffer<float>& last = stages_[(K_PIPELINE_STAGES - 1) % 2];
                    const std::optional<std::vector<float>> out =
                        session_.read_back(last, {0, workload_.size});
                    if (!out)
                        return false;
                    for (const float value : *out)
                        if (value != expected_pipeline_output())
                            return false;
                    return true;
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
                /** @brief Records stage @p s, which writes stage array s mod 2. */
                void record_stage(std::size_t s)
                {
                    const SushiRuntime::Buffer<float>& input =
                        s == 0 ? start_ : stages_[(s - 1) % 2];
                    const SushiRuntime::Buffer<float>& output = stages_[s % 2];
                    const float alpha = K_PIPELINE_ALPHA;
                    const float* x = x_.data();
                    const float* in = input.data();
                    float* out = output.data();
                    session_.graph().add(workload_.size, SushiRuntime::Reads(x_, input),
                                         SushiRuntime::Writes(output),
                                         [alpha, x, in, out](std::size_t i)
                                         { out[i] = alpha * x[i] + in[i]; });
                }

                GraphSession session_;                 /**< The runtime and its graph. */
                CallShape shape_;                      /**< How a sample runs. */
                WorkloadShape workload_;               /**< The element count and the steps. */
                SushiRuntime::Buffer<float> x_;        /**< The x array, every element one. */
                SushiRuntime::Buffer<float> start_;    /**< The first stage's zero input. */
                SushiRuntime::Buffer<float> stages_[2]; /**< The ping-ponged stage outputs. */
        };
    } // namespace

    std::unique_ptr<WorkloadRunner> make_pipeline_runner(const RowSetup& setup)
    {
        return std::make_unique<PipelineRunner>(setup);
    }
} // namespace GraphRuntimes
