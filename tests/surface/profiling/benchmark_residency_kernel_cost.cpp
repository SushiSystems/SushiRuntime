/**************************************************************************/
/* benchmark_residency_kernel_cost.cpp                                    */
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
 * @file benchmark_residency_kernel_cost.cpp
 * @brief Measures the wall time per node of a chain of kernels over Shared and over Device buffers.
 * @see tests/surface/profiling/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/region.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/measurement/measurement.hpp>

#include "support/runtime_environment.hpp"

using namespace SushiRuntime;
using SushiRuntime::Test::RunStatistics;

namespace
{
    constexpr std::size_t K_NODES = 100;
    constexpr std::size_t K_LONG_NODES = 5000;
    constexpr std::size_t K_BALLAST_FLOATS = std::size_t{1} << 29;
    constexpr std::size_t K_MANY_BUFFERS = 1500;
    constexpr std::size_t K_MANY_FLOATS = std::size_t{1} << 18;
    constexpr std::size_t K_PAGE_FLOATS = 16384;
    constexpr std::size_t K_SMALL_ELEMENTS = 256;
    constexpr std::size_t K_LARGE_ELEMENTS = std::size_t{1} << 22;
    constexpr std::size_t K_RUNS = 30;
    constexpr std::size_t K_WARMUP_RUNS = 5;
    constexpr double K_NANOSECONDS_PER_MICROSECOND = 1000.0;

    /** @brief Names one row: the residency of every buffer, the element count, and whether the host reads between runs. */
    struct Row
    {
        const char* name;       /**< The case name in the report line. */
        Residency residency;    /**< The residency of every buffer of the chain. */
        std::size_t elements;   /**< The elements each node writes. */
        bool host_reads;        /**< Whether the host reads the last buffer after each run, as a training step does. */
        bool force_scheduler;   /**< Whether the run is kept on the scheduler instead of the chain layer. */
        std::size_t nodes;      /**< The kernels of the chain. */
        bool arena;             /**< Whether every node's buffer is a window of one shared buffer, as SushiAI packs a step. */
        bool ballast;           /**< Whether a 2 GiB buffer of the row's residency, which no node touches, is alive during the run. */
        bool many;              /**< Whether K_MANY_BUFFERS buffers of 1 MiB, which no node touches, are alive during the run. */
        bool host_writes;       /**< Whether the host writes one float of every 64 KiB of the idle buffers after each run. */
    };

    /**
     * @brief Owns a graph of a given number of dependent kernels, each over its own buffer of one residency.
     *
     * Neither copied nor moved: the kernels hold the buffers' addresses.
     */
    class ResidencyChain
    {
        public:
            /** @brief Records the chain on the program's default runtime, or on its runtime forced onto the scheduler. */
            ResidencyChain(Residency residency, std::size_t elements, bool force_scheduler, std::size_t nodes, bool arena)
                : runtime_(TestSupport::RuntimeEnvironment::layer_runtime(force_scheduler)),
                  graph_(runtime_.graph())
            {
                if (arena)
                    record_arena(residency, elements, nodes);
                else
                    record_buffers(residency, elements, nodes);
            }

            ResidencyChain(const ResidencyChain&) = delete;
            ResidencyChain& operator=(const ResidencyChain&) = delete;
            ResidencyChain(ResidencyChain&&) = delete;
            ResidencyChain& operator=(ResidencyChain&&) = delete;

            /** @brief Returns the graph. */
            Graph& graph() noexcept { return graph_; }

            /** @brief Reads the first element of the last node's output through the host, as a step's readback does. */
            float read_last_on_host() const
            {
                return buffers_.back().read_range(ElementRange{last_offset_, 1}).value().front();
            }

        private:
            /** @brief Records the chain over one buffer per node. */
            void record_buffers(Residency residency, std::size_t elements, std::size_t nodes)
            {
                buffers_.reserve(nodes);
                for (std::size_t node = 0; node < nodes; ++node)
                    buffers_.push_back(runtime_.buffer<float>(elements, DeviceIndex{0}, residency).value());

                float* first = buffers_[0].data();
                graph_.add(elements, Reads{}, Writes(buffers_[0]),
                           [first](std::size_t i) { first[i] = static_cast<float>(i); });
                for (std::size_t node = 1; node < nodes; ++node)
                {
                    const float* in = buffers_[node - 1].data();
                    float* out = buffers_[node].data();
                    graph_.add(elements, Reads(buffers_[node - 1]), Writes(buffers_[node]),
                               [in, out](std::size_t i) { out[i] = in[i] + 1.0f; });
                }
            }

            /** @brief Records the chain over windows of one buffer, node k writing window k and reading window k - 1. */
            void record_arena(Residency residency, std::size_t elements, std::size_t nodes)
            {
                buffers_.push_back(runtime_.buffer<float>(elements * nodes, DeviceIndex{0}, residency).value());
                const Buffer<float>& whole = buffers_.front();
                float* base = whole.data();

                graph_.add(elements, Reads{}, Writes(whole.region(ElementRange{0, elements})),
                           [base](std::size_t i) { base[i] = static_cast<float>(i); });
                for (std::size_t node = 1; node < nodes; ++node)
                {
                    const float* in = base + (node - 1) * elements;
                    float* out = base + node * elements;
                    graph_.add(elements, Reads(whole.region(ElementRange{(node - 1) * elements, elements})),
                               Writes(whole.region(ElementRange{node * elements, elements})),
                               [in, out](std::size_t i) { out[i] = in[i] + 1.0f; });
                }
                last_offset_ = (nodes - 1) * elements;
            }

            Runtime& runtime_;                   /**< The program's runtime of the row's layer. */
            std::vector<Buffer<float>> buffers_; /**< One output buffer per node. */
            Graph graph_;                        /**< The recorded nodes. */
            std::size_t last_offset_ = 0;        /**< First element of the last node's output in the last buffer. */
    };

    /** @brief Writes one float of every K_PAGE_FLOATS of each Shared buffer of @p buffers through its host address. */
    void touch_on_host(std::vector<Buffer<float>>& buffers)
    {
        for (Buffer<float>& buffer : buffers)
        {
            float* host = buffer.data();
            for (std::size_t element = 0; element < buffer.size(); element += K_PAGE_FLOATS)
                host[element] = 1.0f;
        }
    }

    /** @brief Runs @p row's chain K_RUNS times after K_WARMUP_RUNS and returns microseconds per node of each run. */
    RunStatistics measure_row(const Row& row)
    {
        std::vector<Buffer<float>> idle;
        Runtime& runtime = TestSupport::RuntimeEnvironment::runtime();
        if (row.ballast)
            idle.push_back(runtime.buffer<float>(K_BALLAST_FLOATS, DeviceIndex{0}, row.residency).value());
        if (row.many)
            for (std::size_t buffer = 0; buffer < K_MANY_BUFFERS; ++buffer)
                idle.push_back(runtime.buffer<float>(K_MANY_FLOATS, DeviceIndex{0}, row.residency).value());
        ResidencyChain chain(row.residency, row.elements, row.force_scheduler, row.nodes, row.arena);
        for (std::size_t run = 0; run < K_WARMUP_RUNS; ++run)
            EXPECT_TRUE(chain.graph().run().has_value());

        std::vector<double> per_node;
        per_node.reserve(K_RUNS);
        for (std::size_t run = 0; run < K_RUNS; ++run)
        {
            const auto start = std::chrono::steady_clock::now();
            EXPECT_TRUE(chain.graph().run().has_value());
            const auto end = std::chrono::steady_clock::now();
            per_node.push_back(std::chrono::duration<double, std::nano>(end - start).count() /
                               K_NANOSECONDS_PER_MICROSECOND / static_cast<double>(row.nodes));
            if (row.host_reads)
                EXPECT_EQ(chain.read_last_on_host(), static_cast<float>(row.nodes - 1));
            if (row.host_writes)
                touch_on_host(idle);
        }
        return SushiRuntime::Test::summarize(std::move(per_node));
    }
} // namespace

/**
 * @brief Measures the microseconds per node of one chain run for each residency, element count, host read and layer.
 *
 * A row whose Shared figure stays far above its Device figure at 256 elements shows a fixed cost per
 * kernel launch over Shared memory that the kernel's own work does not explain.
 */
TEST(Benchmark_ResidencyKernelCost, WallTimePerNodeOverSharedAndDeviceBuffers)
{
    const Row rows[] = {
        {"device_small", Residency::Device, K_SMALL_ELEMENTS, false, false, K_NODES, false, false, false, false},
        {"shared_small", Residency::Shared, K_SMALL_ELEMENTS, false, false, K_NODES, false, false, false, false},
        {"device_small_host_reads", Residency::Device, K_SMALL_ELEMENTS, true, false, K_NODES, false, false, false, false},
        {"shared_small_host_reads", Residency::Shared, K_SMALL_ELEMENTS, true, false, K_NODES, false, false, false, false},
        {"device_large", Residency::Device, K_LARGE_ELEMENTS, false, false, K_NODES, false, false, false, false},
        {"shared_large", Residency::Shared, K_LARGE_ELEMENTS, false, false, K_NODES, false, false, false, false},
        {"shared_large_host_reads", Residency::Shared, K_LARGE_ELEMENTS, true, false, K_NODES, false, false, false, false},
        {"device_small_scheduler", Residency::Device, K_SMALL_ELEMENTS, false, true, K_NODES, false, false, false, false},
        {"shared_small_scheduler", Residency::Shared, K_SMALL_ELEMENTS, false, true, K_NODES, false, false, false, false},
        {"shared_small_host_reads_scheduler", Residency::Shared, K_SMALL_ELEMENTS, true, true, K_NODES, false, false, false, false},
        {"shared_small_long_scheduler", Residency::Shared, K_SMALL_ELEMENTS, false, true, K_LONG_NODES, false, false, false, false},
        {"shared_small_long", Residency::Shared, K_SMALL_ELEMENTS, false, false, K_LONG_NODES, false, false, false, false},
        {"shared_small_arena_scheduler", Residency::Shared, K_SMALL_ELEMENTS, false, true, K_NODES, true, false, false, false},
        {"shared_small_arena_long_scheduler", Residency::Shared, K_SMALL_ELEMENTS, false, true, K_LONG_NODES, true, false, false, false},
        {"shared_small_arena_long", Residency::Shared, K_SMALL_ELEMENTS, false, false, K_LONG_NODES, true, false, false, false},
        {"device_small_arena_long_scheduler", Residency::Device, K_SMALL_ELEMENTS, false, true, K_LONG_NODES, true, false, false, false},
        {"device_small_ballast", Residency::Device, K_SMALL_ELEMENTS, false, false, K_NODES, false, true, false, false},
        {"shared_small_ballast", Residency::Shared, K_SMALL_ELEMENTS, false, false, K_NODES, false, true, false, false},
        {"shared_small_ballast_scheduler", Residency::Shared, K_SMALL_ELEMENTS, false, true, K_NODES, false, true, false, false},
        {"shared_small_ballast_host_writes", Residency::Shared, K_SMALL_ELEMENTS, false, false, K_NODES, false, true, false, true},
        {"device_small_many", Residency::Device, K_SMALL_ELEMENTS, false, false, K_NODES, false, false, true, false},
        {"shared_small_many", Residency::Shared, K_SMALL_ELEMENTS, false, false, K_NODES, false, false, true, false},
        {"shared_small_many_host_writes", Residency::Shared, K_SMALL_ELEMENTS, false, false, K_NODES, false, false, true, true},
    };

    for (const Row& row : rows)
    {
        const RunStatistics statistics = measure_row(row);
        SushiRuntime::Test::MeasurementLabel label;
        label.benchmark = "residency_kernel_cost";
        label.case_name = row.name;
        label.unit = "us_per_node";
        label.problem_size = row.elements;
        std::printf("%s nodes=%zu\n", SushiRuntime::Test::format_measurement(label, statistics).c_str(), row.nodes);
        std::fflush(stdout);
    }
}
