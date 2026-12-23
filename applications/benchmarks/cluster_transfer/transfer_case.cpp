/**************************************************************************/
/* transfer_case.cpp                                                      */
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
 * @file transfer_case.cpp
 * @brief Implements the cases of the cluster_transfer benchmark.
 * @author Mustafa Garip
 */

#include "transfer_case.hpp"

#include <chrono>

#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>

#include "increment_kernel.hpp"

namespace ClusterTransfer
{
    namespace
    {
        /** @brief Holds the period of the input's pattern, so a float holds each value exactly. */
        constexpr std::size_t K_PATTERN_PERIOD = 1024;

        /** @brief Returns the input's element at @p index when its first one is @p base. */
        constexpr float input_element(float base, std::size_t index) noexcept
        {
            return base + static_cast<float>(index % K_PATTERN_PERIOD);
        }

        /** @brief Allocates a buffer on the first device and shares it with the cluster. */
        SushiRuntime::Buffer<float> shared_buffer(SushiRuntime::Runtime& runtime,
                                                  SushiRuntime::Distributed::Cluster& cluster,
                                                  std::size_t elements,
                                                  SushiRuntime::Residency memory)
        {
            return cluster.share(
                runtime.buffer<float>(elements, SushiRuntime::DeviceIndex{0}, memory).value());
        }
    } // namespace

    TransferCase::TransferCase(SushiRuntime::Runtime& runtime,
                               SushiRuntime::Distributed::Cluster& cluster, std::size_t elements,
                               SushiRuntime::Residency memory)
        : runtime_(runtime), cluster_(cluster),
          input_(shared_buffer(runtime, cluster, elements, memory)),
          output_(shared_buffer(runtime, cluster, elements, memory)), task_(runtime.graph())
    {
        const float* input = input_.data();
        float* output = output_.data();
        SushiRuntime::NodeOptions options;
        options.operation = K_INCREMENT;
        task_.add(elements, SushiRuntime::Reads(input_), SushiRuntime::Writes(output_),
                  [input, output](std::size_t index) { increment_element(input, output, index); },
                  options);
        task_.compile().value();
    }

    std::size_t TransferCase::bytes_moved(Traffic traffic) const noexcept
    {
        const std::size_t output_bytes = output_.size() * sizeof(float);
        return traffic == Traffic::BothWays ? 2 * output_bytes : output_bytes;
    }

    CaseResult TransferCase::run(Traffic traffic, std::size_t warm_ups, std::size_t samples)
    {
        CaseResult result;
        double milliseconds = 0.0;
        renew_input();
        result.failure = run_once(milliseconds);
        for (std::size_t sample = 0; sample < warm_ups + samples && result.failure.empty();
             ++sample)
        {
            if (traffic == Traffic::BothWays)
                renew_input();
            result.failure = run_once(milliseconds);
            if (sample >= warm_ups)
                result.milliseconds.push_back(milliseconds);
        }
        return result;
    }

    void TransferCase::renew_input()
    {
        base_ += 1.0f;
        auto graph = runtime_.graph();
        graph.add(input_.size(), SushiRuntime::Out(input_),
                  [base = base_](std::size_t index, float* input)
                  {
                      input[index] = input_element(base, index);
                  });
        graph.run().value();
    }

    std::string TransferCase::run_once(double& milliseconds)
    {
        const std::uint64_t sent = cluster_.offloaded();
        const std::uint64_t taken_back = cluster_.redispatched();

        const auto begin = std::chrono::steady_clock::now();
        task_.run().value();
        const auto end = std::chrono::steady_clock::now();

        milliseconds = std::chrono::duration<double, std::milli>(end - begin).count();
        if (cluster_.offloaded() != sent + 1 || cluster_.redispatched() != taken_back)
            return "the master ran a sample itself";
        return holds_result() ? std::string() : "a sample wrote a wrong output";
    }

    bool TransferCase::holds_result() const
    {
        const SushiRuntime::Result<std::vector<float>> output =
            output_.read_range({0, output_.size()});
        if (!output)
            return false;
        for (std::size_t index = 0; index < output->size(); ++index)
        {
            if ((*output)[index] != input_element(base_, index) + 1.0f)
                return false;
        }
        return true;
    }
} // namespace ClusterTransfer
