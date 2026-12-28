/**************************************************************************/
/* replay_demo.cpp                                                        */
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
 * @file replay_demo.cpp
 * @brief Runs one graph of small kernels as a chain and as a replay, and prints the recording.
 * @author Mustafa Garip
 * @see docs/guides/REPLAY_GUIDE.md
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <cstdio>
#include <vector>

#include <SushiRuntime/sushiruntime.hpp>

using namespace SushiRuntime;

namespace
{
    /** @brief Counters of the field, each raised by a kernel of its own. */
    constexpr std::size_t K_COUNTERS = 64;

    /** @brief Steps before the timed ones, in which a replay records and settles on a layout. */
    constexpr std::size_t K_WARM_UP_STEPS = 256;

    /** @brief Steps of the timed run. */
    constexpr std::size_t K_STEPS = 2000;

    /** @brief Holds what the runs of one graph left and how the timed one went. */
    struct Outcome
    {
            std::uint32_t total = 0; /**< The sum of the counters after the last step. */
            double step_us = 0.0;    /**< Wall time of a timed step, in microseconds. */
            RunReport report;        /**< The report of the timed run. */
    };

    /** @brief Returns the word the demo prints for an execution layer. */
    const char* word_for(ExecutionLayer layer) noexcept
    {
        switch (layer)
        {
            case ExecutionLayer::Scheduler: return "scheduler";
            case ExecutionLayer::Chain: return "chain";
            case ExecutionLayer::Replay: return "replay";
            case ExecutionLayer::Host: break;
        }
        return "host";
    }

    /** @brief Steps a graph of one kernel per counter and one that adds them up. */
    Outcome run_counters(Runtime& runtime, bool allow_replay)
    {
        auto counters =
            runtime.buffer<std::uint32_t>(K_COUNTERS, DeviceIndex{0}, Residency::Device).value();
        auto total = runtime.buffer<std::uint32_t>(1).value();
        counters.write_range({0, K_COUNTERS}, std::vector<std::uint32_t>(K_COUNTERS, 0)).value();

        auto graph = runtime.graph();
        std::uint32_t* cells = counters.data();
        for (std::size_t counter = 0; counter < K_COUNTERS; ++counter)
            graph.add(std::size_t{1}, Reads(), Writes(counters.region({counter, 1})),
                      [cells, counter](std::size_t) { ++cells[counter]; });
        std::uint32_t* sum = total.data();
        graph.add(std::size_t{1}, Reads(counters), Writes(total),
                  [cells, sum](std::size_t)
                  {
                      std::uint32_t added = 0;
                      for (std::size_t counter = 0; counter < K_COUNTERS; ++counter)
                          added += cells[counter];
                      *sum = added;
                  });

        // A plan the device cannot record runs as a chain and leaves the same bytes.
        graph.allow_replay(allow_replay);

        graph.run(K_WARM_UP_STEPS).value();
        const auto started = std::chrono::steady_clock::now();
        const RunReport report = graph.run(K_STEPS).value();
        const std::chrono::duration<double, std::micro> took =
            std::chrono::steady_clock::now() - started;
        return Outcome{total.read_range({0, 1}).value()[0],
                       took.count() / static_cast<double>(K_STEPS), report};
    }

    /** @brief Prints the layer that ran and, for a replay, what it recorded. */
    void print_run(const char* asked, const Outcome& outcome)
    {
        std::printf("  %s: ran on the %s, %.1f us a step  (depends on the machine)\n", asked,
                    word_for(outcome.report.layer), outcome.step_us);
        if (outcome.report.layer != ExecutionLayer::Replay)
            return;
        const ReplayStatistics& recorded = outcome.report.replay;
        std::printf("    recorded as %s: lanes %u, edges %zu, idle kernels %zu, steps a launch %zu\n",
                    name_of(recorded.layout), static_cast<unsigned>(recorded.lanes), recorded.edges,
                    recorded.idle_kernels, recorded.steps_per_launch);
        std::printf("    a step was priced at %.1f us and measured at %.1f\n",
                    recorded.predicted_step_us, recorded.measured_step_us);
    }

    /**
     * @brief Runs the graph on both layers.
     * @return 0 when both leave the sum the host expects.
     */
    int run_demo()
    {
        auto runtime = Runtime::create().value();
        const Outcome chained = run_counters(runtime, false);
        const Outcome replayed = run_counters(runtime, true);

        const auto expected = static_cast<std::uint32_t>(K_COUNTERS * (K_WARM_UP_STEPS + K_STEPS));
        const bool is_correct = chained.total == expected && replayed.total == expected;

        std::printf("replay_demo: %zu kernels into one, %zu steps\n", K_COUNTERS, K_STEPS);
        print_run("without a replay", chained);
        print_run("allow_replay(true)", replayed);
        std::printf("  totals = %u, %u  (expected %u)\n", static_cast<unsigned>(chained.total),
                    static_cast<unsigned>(replayed.total), static_cast<unsigned>(expected));
        std::printf("  result: %s\n", is_correct ? "CORRECT" : "WRONG");
        return is_correct ? 0 : 1;
    }
} // namespace

int main()
{
    return run_demo();
}
