/**************************************************************************/
/* benchmark_plan_cycle.cpp                                               */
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
 * @file benchmark_plan_cycle.cpp
 * @brief Measures the host time per node of rerunning, rebuilding and rebuilding tiles of a Graph.
 * @see tests/surface/api/graph/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdio>
#include <thread>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/measurement/measurement.hpp>

using namespace SushiRuntime;

/** @brief Measures the record, build and run cycle of a Graph across node counts. */
namespace PlanCycleTests
{
    using SushiRuntime::Test::MeasurementLabel;
    using SushiRuntime::Test::RunStatistics;

    namespace
    {
        /** @brief Names the cycles one iteration can time. */
        enum class Cycle
        {
            Rerun,          /**< Runs a plan that is already built. */
            Rebuild,        /**< Clears the graph, records the same nodes again and runs. */
            Tiles,          /**< As RebuildChanged, with each node writing a disjoint region of one buffer. */
            RebuildChanged  /**< As Rebuild, with the last rule renamed each time, so the plan is built. */
        };

        /** @brief Returns the row name of a cycle. */
        const char* row_name(Cycle cycle) noexcept
        {
            switch (cycle)
            {
                case Cycle::Rerun:
                    return "rerun";
                case Cycle::Rebuild:
                    return "rebuild";
                case Cycle::Tiles:
                    return "tiles";
                case Cycle::RebuildChanged:
                    break;
            }
            return "rebuild_changed";
        }

        /**
         * @brief Records @p nodes trivial launches: each on its own buffer, or each on its own
         *        element of the first buffer for the tiles cycle.
         * @param iteration Its parity names the last rule in the tiles and rebuild_changed cycles.
         */
        void record(Graph& graph, std::vector<Buffer<int>>& buffers, std::size_t nodes, Cycle cycle,
                    std::size_t iteration)
        {
            for (std::size_t i = 0; i < nodes; ++i)
            {
                if (cycle == Cycle::Tiles)
                {
                    int* out = buffers[0].data();
                    graph.add(std::size_t{1}, Reads{}, Writes(buffers[0].region({i, 1})),
                              [out, i](std::size_t) { out[i] += 1; });
                    continue;
                }
                int* out = buffers[i].data();
                graph.add(std::size_t{1}, Reads{}, Writes(buffers[i]),
                          [out](std::size_t) { out[0] += 1; });
            }
            if (cycle == Cycle::RebuildChanged || cycle == Cycle::Tiles)
                graph.name(iteration % 2 == 0 ? "even" : "odd");
        }

        /**
         * @brief Times @p iterations of one cycle over @p nodes nodes per timed run.
         * @return The host time per node of one iteration.
         */
        RunStatistics measure_cycle(Cycle cycle, std::size_t nodes, std::size_t iterations)
        {
            auto rt = Runtime::create().value();
            rt.set_rebalancer_enabled(false);

            std::vector<Buffer<int>> buffers;
            const std::size_t buffer_count = cycle == Cycle::Tiles ? 1 : nodes;
            const std::size_t elements = cycle == Cycle::Tiles ? nodes : 1;
            buffers.reserve(buffer_count);
            for (std::size_t b = 0; b < buffer_count; ++b)
            {
                buffers.push_back(rt.buffer<int>(elements).value());
                for (std::size_t e = 0; e < elements; ++e)
                    buffers.back()[e] = 0;
            }

            auto graph = rt.graph();
            record(graph, buffers, nodes, cycle, 0);
            // The first run builds the plan, so a rerun iteration times no build.
            graph.run(std::size_t{1}).value();

            const double node_iterations = double(iterations) * double(nodes);
            return SushiRuntime::Test::measure([&]() -> double
            {
                const auto t0 = std::chrono::steady_clock::now();
                for (std::size_t k = 0; k < iterations; ++k)
                {
                    if (cycle != Cycle::Rerun)
                    {
                        graph.clear();
                        record(graph, buffers, nodes, cycle, k + 1);
                    }
                    graph.run(std::size_t{1}).value();
                }
                const auto t1 = std::chrono::steady_clock::now();
                return std::chrono::duration<double, std::nano>(t1 - t0).count() / node_iterations;
            });
        }
    } // namespace

    /**
     * @brief Measures the host time per node of each cycle at 1, 16 and 256 nodes.
     *
     * rebuild_changed minus rerun is the build cost docs/design/PLAN_BUILD_COST/README.md owns.
     */
    TEST(Benchmark_PlanCycle, HostTimePerNodeOfEachCycle)
    {
        struct Case { std::size_t nodes; std::size_t iterations; };
        const Case cases[] = {
            {1,   2000},
            {16,  200},
            {256, 20},
        };
        const Cycle cycles[] = {Cycle::Rerun, Cycle::Rebuild, Cycle::Tiles, Cycle::RebuildChanged};

        // A default-configured runtime starts one worker per hardware thread.
        const std::size_t workers = std::thread::hardware_concurrency();

        std::printf("\n=== Plan cycle cost (host time per node, median of %zu runs) ===\n",
                    SushiRuntime::Test::K_DEFAULT_RUN_COUNT);
        std::printf("  %8s | %8s | %12s\n", "row", "nodes", "ns/node");
        for (const Cycle cycle : cycles)
        {
            for (const Case& c : cases)
            {
                const RunStatistics m = measure_cycle(cycle, c.nodes, c.iterations);
                std::printf("  %8s | %8zu | %12.1f\n", row_name(cycle), c.nodes, m.median);

                MeasurementLabel label;
                label.benchmark    = "plan_cycle";
                label.case_name    = row_name(cycle);
                label.unit         = "ns_per_node";
                label.worker_count = workers;
                label.problem_size = c.nodes;
                SushiRuntime::Test::print_measurement(label, m);
            }
        }
        std::printf("  -> rebuild keeps the plan; rebuild_changed minus rerun is the build cost,\n"
                    "     which the zones plan.build, plan.compile, plan.prepare and plan.classify split.\n");
    }
} // namespace PlanCycleTests
