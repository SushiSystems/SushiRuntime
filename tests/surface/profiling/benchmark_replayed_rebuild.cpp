/**************************************************************************/
/* benchmark_replayed_rebuild.cpp                                         */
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
 * @file benchmark_replayed_rebuild.cpp
 * @brief Splits the host time of a replayed chain recorded again every run into its zones.
 * @see tests/surface/profiling/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiProfiler/record/run_record.hpp>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/measurement/measurement.hpp>

#include "test_register_profiler_parts/profiled_pipelines.hpp"

using namespace SushiRuntime;
using SushiRuntime::Test::RunStatistics;

namespace
{
    constexpr std::size_t K_NODES = 256;
    constexpr std::uint32_t K_RUNS = 100;
    constexpr std::size_t K_WARMUP_RUNS = 10;
    constexpr double K_NANOSECONDS_PER_MICROSECOND = 1000.0;

    /** @brief Names the zones a row splits, in the order a run enters them. */
    constexpr const char* K_ZONES[] = {"plan.build",  "plan.compile",   "chain.settle", "chain.refresh",
                                       "chain.update", "chain.prepare", "chain.lanes",  "chain.probe_costs",
                                       "chain.record", "chain.finalize", "chain.replay", "chain.wait"};
    constexpr std::size_t K_ZONE_COUNT = sizeof(K_ZONES) / sizeof(K_ZONES[0]);

    /** @brief Names how each run records the chain again. */
    enum class RecordedAgain : std::uint8_t
    {
        Renamed, /**< The graph's name changes every run, so its plan is built from nothing. */
        Same,    /**< The same kernels with the same captures, so the plan and its recording are kept. */
        Changed  /**< The same kernels with a captured value that changes every run. */
    };

    /** @brief Returns the name of a row's case. */
    const char* case_name(RecordedAgain again) noexcept
    {
        switch (again)
        {
            case RecordedAgain::Renamed:
                return "rebuild";
            case RecordedAgain::Same:
                return "reuse";
            case RecordedAgain::Changed:
                break;
        }
        return "reuse_changed";
    }

    /** @brief Holds what one row measured, in microseconds a node. */
    struct RowStatistics
    {
        RunStatistics recording;   /**< clear() and the K_NODES add() calls. */
        RunStatistics run_wall;    /**< Graph::run() of one step. */
        std::vector<double> zones; /**< The median of each K_ZONES entry. */
        bool replayed = true;      /**< Whether every run took the replay layer. */
    };

    /**
     * @brief Owns a graph of K_NODES dependent one-item kernels over one buffer, recorded again
     *        before every run, on the program's runtime of the default shape.
     *
     * Neither copied nor moved: the kernels hold the buffer's address.
     */
    class RerecordedChain
    {
        public:
            /** @brief Places the K_NODES + 1 counters and lets the graph replay. */
            RerecordedChain()
                : runtime_(TestSupport::RuntimeEnvironment::runtime(SessionTests::SessionPipeline::chain_config())),
                  values_(runtime_.buffer<std::int32_t>(K_NODES + 1).value()), graph_(runtime_.graph())
            {
                graph_.allow_replay(true);
            }

            RerecordedChain(const RerecordedChain&) = delete;
            RerecordedChain& operator=(const RerecordedChain&) = delete;
            RerecordedChain(RerecordedChain&&) = delete;
            RerecordedChain& operator=(RerecordedChain&&) = delete;

            /** @brief Clears the graph and records the chain again as @p again says, for run @p run. */
            void record(RecordedAgain again, std::size_t run)
            {
                graph_.clear();
                const std::int32_t added = again == RecordedAgain::Changed ? static_cast<std::int32_t>(run % 2 + 1) : 1;
                std::int32_t* base = values_.data();
                for (std::size_t k = 0; k < K_NODES; ++k)
                {
                    const std::int32_t* in = base + k;
                    std::int32_t* out = base + k + 1;
                    graph_.add(std::size_t{1}, Reads(values_.region({k, 1})), Writes(values_.region({k + 1, 1})),
                               [in, out, added](std::size_t) { out[0] = in[0] + added; });
                }
                if (again == RecordedAgain::Renamed)
                    graph_.name(run % 2 == 0 ? "even" : "odd");
            }

            /** @brief Returns the graph. */
            Graph& graph() noexcept { return graph_; }

        private:
            Runtime& runtime_;            /**< The program's runtime of the default shape. */
            Buffer<std::int32_t> values_; /**< The K_NODES + 1 counters. */
            Graph graph_;                 /**< The recorded nodes. */
    };

    /** @brief Returns the microseconds a node of every zone called @p name in @p period. */
    double zone_microseconds(const SushiProfiler::RunRecord& record, const SushiProfiler::PeriodRecord& period,
                             const char* name)
    {
        std::uint64_t nanoseconds = 0;
        for (const SushiProfiler::ZoneTree& tree : period.zones)
            for (const SushiProfiler::ZoneNode& node : tree.nodes)
                if (record.sites[node.site].name == name)
                    nanoseconds += node.inclusive_ns;
        return static_cast<double>(nanoseconds) / K_NANOSECONDS_PER_MICROSECOND / static_cast<double>(K_NODES);
    }

    /** @brief Measures K_RUNS runs of @p chain recorded again as @p again says, one per period. */
    RowStatistics measure_row(RerecordedChain& chain, RecordedAgain again)
    {
        for (std::size_t run = 0; run < K_WARMUP_RUNS; ++run)
        {
            chain.record(again, run);
            EXPECT_TRUE(chain.graph().run().has_value());
        }

        RowStatistics row;
        std::vector<double> recording;
        std::vector<double> wall;
        const SushiProfiler::RunRecord record = SessionTests::record_periods_without_source(
            0, K_RUNS,
            [&](std::uint32_t period, SushiProfiler::PeriodTimeline&)
            {
                const auto start = std::chrono::steady_clock::now();
                chain.record(again, K_WARMUP_RUNS + period);
                const auto recorded = std::chrono::steady_clock::now();
                const auto report = chain.graph().run();
                const auto end = std::chrono::steady_clock::now();
                EXPECT_TRUE(report.has_value());
                if (!report.has_value() || report.value().layer != ExecutionLayer::Replay)
                    row.replayed = false;
                recording.push_back(std::chrono::duration<double, std::nano>(recorded - start).count() /
                                    K_NANOSECONDS_PER_MICROSECOND / static_cast<double>(K_NODES));
                wall.push_back(std::chrono::duration<double, std::nano>(end - recorded).count() /
                               K_NANOSECONDS_PER_MICROSECOND / static_cast<double>(K_NODES));
            });

        for (const char* zone : K_ZONES)
        {
            std::vector<double> values;
            for (const SushiProfiler::PeriodRecord& period : record.periods)
                values.push_back(zone_microseconds(record, period, zone));
            row.zones.push_back(SushiRuntime::Test::summarize(std::move(values)).median);
        }
        row.recording = SushiRuntime::Test::summarize(std::move(recording));
        row.run_wall = SushiRuntime::Test::summarize(std::move(wall));
        return row;
    }

    /** @brief Prints one row as a single line of key=value pairs, opened by the measurement prefix. */
    void print_row(RecordedAgain again, const RowStatistics& row)
    {
        std::string zones;
        for (std::size_t zone = 0; zone < K_ZONE_COUNT; ++zone)
        {
            char pair[96];
            std::snprintf(pair, sizeof(pair), " %s=%.4g", K_ZONES[zone], row.zones[zone]);
            zones += pair;
        }
        std::printf("%s benchmark=replayed_rebuild case=%s unit=us_per_node nodes=%zu runs=%zu build=%s layer=%s "
                    "recording_median=%.4g run_wall_median=%.4g run_wall_min=%.4g run_wall_max=%.4g%s\n",
                    SushiRuntime::Test::K_MEASUREMENT_PREFIX, case_name(again), K_NODES, row.run_wall.run_count,
                    SushiRuntime::Test::build_type(), row.replayed ? "replay" : "other", row.recording.median,
                    row.run_wall.median, row.run_wall.minimum, row.run_wall.maximum, zones.c_str());
        std::fflush(stdout);
    }
} // namespace

/**
 * @brief Splits the host microseconds a node of a replayed chain recorded again every run into
 *        its zones: a plan built from nothing, a plan reused with the same captures, and a plan
 *        reused with a changed capture.
 */
TEST(Benchmark_ReplayedRebuild, ZonesOfAReplayedChainRecordedAgainEveryRun)
{
    std::printf("\n=== Zones of a replayed chain of %zu nodes recorded again every run (%u runs a row, "
                "microseconds a node) ===\n",
                K_NODES, K_RUNS);
    for (const RecordedAgain again : {RecordedAgain::Renamed, RecordedAgain::Same, RecordedAgain::Changed})
    {
        RerecordedChain chain;
        print_row(again, measure_row(chain, again));
    }
}
