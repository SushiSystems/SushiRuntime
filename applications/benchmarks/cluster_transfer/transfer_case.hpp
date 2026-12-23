/**************************************************************************/
/* transfer_case.hpp                                                      */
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
 * @file transfer_case.hpp
 * @brief Declares one case of the cluster_transfer benchmark: a task with buffers of one size.
 * @author Mustafa Garip
 * @see applications/benchmarks/cluster_transfer/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/distributed/cluster.hpp>

namespace ClusterTransfer
{
    /** @brief Names what one sample moves over the network. */
    enum class Traffic : std::uint8_t
    {
        BothWays,   /**< The input is new, so the worker pulls it; the output comes back. */
        OutputOnly, /**< The worker still holds the input; only the output travels. */
    };

    /** @brief Holds the samples of one case, or why it has none. */
    struct CaseResult
    {
        std::vector<double> milliseconds; /**< One round trip per timed sample. */
        std::string failure;              /**< Why the case failed, or empty. */
    };

    /** @brief Sends one task to the worker again and again and times each round trip. */
    class TransferCase final
    {
        public:
            /**
             * @brief Allocates one input and one output and compiles the task between them.
             * @param cluster The master attached to @p runtime, with the worker registered.
             * @param elements Holds the floats of each buffer.
             */
            TransferCase(SushiRuntime::Runtime& runtime,
                         SushiRuntime::Distributed::Cluster& cluster, std::size_t elements,
                         SushiRuntime::Residency memory);

            /** @brief Returns how many bytes a sample moves over the network. */
            [[nodiscard]] std::size_t bytes_moved(Traffic traffic) const noexcept;

            /**
             * @brief Runs the untimed samples and then the timed ones.
             *
             * A sample the master ran itself and a wrong output fail the case.
             */
            [[nodiscard]] CaseResult run(Traffic traffic, std::size_t warm_ups,
                                         std::size_t samples);

        private:
            /** @brief Writes a new input on the master's device, so the worker's copy is stale. */
            void renew_input();

            /** @brief Runs the task once, stores its time and returns why it failed, or nothing. */
            [[nodiscard]] std::string run_once(double& milliseconds);

            /** @brief Returns whether each element of the output is the input's plus one. */
            [[nodiscard]] bool holds_result() const;

            /// @brief The runtime the graphs come from.
            SushiRuntime::Runtime& runtime_;

            /// @brief The master that sends the task out.
            SushiRuntime::Distributed::Cluster& cluster_;

            /// @brief What the task reads.
            SushiRuntime::Buffer<float> input_;

            /// @brief What the task writes.
            SushiRuntime::Buffer<float> output_;

            /// @brief The task, compiled once and run for every sample.
            SushiRuntime::Graph task_;

            /// @brief The value of the input's first element.
            float base_ = 0.0f;
    };
} // namespace ClusterTransfer
