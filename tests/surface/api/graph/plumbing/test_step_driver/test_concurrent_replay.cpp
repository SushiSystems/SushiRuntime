/**************************************************************************/
/* test_concurrent_replay.cpp                                             */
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
 * @file test_concurrent_replay.cpp
 * @brief Tests that a runtime's replay keeps its own arguments while another runtime of the process works.
 * @see tests/surface/api/graph/plumbing/README.md
 * @author Mustafa Garip
 */

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <thread>

#include <gtest/gtest.h>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/report/run_report.hpp>

using namespace SushiRuntime;

/** @brief Tests that a runtime's replay keeps its own arguments while another runtime of the process works. */
namespace ConcurrentReplayTests
{
    namespace
    {
        /** @brief Names the element type of every buffer here; unsigned, so overflow wraps. */
        using Word = std::uint32_t;

        /** @brief Counts the words of a buffer. */
        constexpr std::size_t K_N = 64;

        /** @brief Counts the kernels of one graph, all of one type. */
        constexpr std::size_t K_NODES = 64;

        /** @brief Counts the graphs each runtime makes and runs. */
        constexpr std::size_t K_ROUNDS = 40;

        /** @brief Lets two threads leave each round's start together. */
        class RoundGate final
        {
            public:
                /** @brief Waits until both threads have come to round @p round, counted from 0. */
                void wait(std::size_t round) noexcept
                {
                    arrived_.fetch_add(1);
                    while (arrived_.load() < 2 * (round + 1))
                    {

                    }
                }

            private:
                std::atomic<std::size_t> arrived_{0}; /**< Arrivals of both threads in all rounds. */
        };

        /** @brief Owns a runtime on the processor alone and a buffer its graphs add to. */
        class Machine final
        {
            public:
                /** @brief Makes the runtime; its kernels add @p step to each word. */
                Machine(Word step, bool replays)
                    : runtime_(Runtime::create(processor_alone()).value()),
                      words_(runtime_.buffer<Word>(K_N).value()), step_(step), replays_(replays)
                {
                    for (std::size_t i = 0; i < K_N; ++i)
                        words_[i] = 0u;
                }

                /** @brief Makes a graph of K_NODES kernels, runs one step of it and returns the layer. */
                ExecutionLayer run_new_graph()
                {
                    Graph graph = runtime_.graph();
                    for (std::size_t node = 0; node < K_NODES; ++node)
                        graph.add(K_N, Reads{}, Writes(words_),
                                  [p = words_.data(), step = step_](std::size_t i) { p[i] += step; });
                    graph.allow_replay(replays_);
                    const ExecutionLayer layer = graph.run(1).value().layer;
                    ++graphs_;
                    return layer;
                }

                /** @brief Counts the words that differ from what this machine's kernels add up to. */
                [[nodiscard]] std::size_t wrong_words() const
                {
                    const Word expected = static_cast<Word>(graphs_ * K_NODES) * step_;
                    std::size_t wrong = 0;
                    for (std::size_t i = 0; i < K_N; ++i)
                        wrong += words_[i] == expected ? 0u : 1u;
                    return wrong;
                }

            private:
                /** @brief Returns the configuration of a runtime that drives the processor and nothing else. */
                static RuntimeConfig processor_alone()
                {
                    RuntimeConfig config;
                    config.devices.include_gpu = false;
                    config.devices.include_accelerator = false;
                    return config;
                }

                Runtime runtime_;        /**< The runtime; first, so it outlives the buffer. */
                Buffer<Word> words_;     /**< Every kernel adds to each word. */
                Word step_;              /**< What a kernel adds. */
                bool replays_;           /**< Whether the graphs may replay. */
                std::size_t graphs_ = 0; /**< Graphs run so far. */
        };

        /** @brief Runs K_ROUNDS new graphs on each machine, both at once, and waits for the end. */
        void run_both(Machine& left, Machine& right)
        {
            RoundGate gate;
            const auto rounds = [&gate](Machine& machine)
            {
                for (std::size_t round = 0; round < K_ROUNDS; ++round)
                {
                    gate.wait(round);
                    machine.run_new_graph();
                }
            };
            std::thread other(rounds, std::ref(right));
            rounds(left);
            other.join();
        }
    } // namespace

    /** @brief Tests that two runtimes that record one kernel at once each write their own buffer. */
    TEST(Medium_ConcurrentReplay, TwoRuntimesThatRecordAtOnceKeepTheirOwnArguments)
    {
        Machine left(1u, true);
        Machine right(1000u, true);
        // Each prices its replays alone first, so the rounds race the recordings and nothing else.
        if (left.run_new_graph() != ExecutionLayer::Replay)
            GTEST_SKIP() << "the processor's backend does not replay";
        right.run_new_graph();

        run_both(left, right);

        EXPECT_EQ(left.wrong_words(), 0u);
        EXPECT_EQ(right.wrong_words(), 0u);
    }

    /** @brief Tests that a runtime that records and one that submits the same kernel each write their own buffer. */
    TEST(Medium_ConcurrentReplay, ARecordingBesideAnotherRuntimesSubmissionsKeepsItsOwnArguments)
    {
        Machine recording(1u, true);
        Machine submitting(1000u, false);
        if (recording.run_new_graph() != ExecutionLayer::Replay)
            GTEST_SKIP() << "the processor's backend does not replay";
        submitting.run_new_graph();

        run_both(recording, submitting);

        EXPECT_EQ(recording.wrong_words(), 0u);
        EXPECT_EQ(submitting.wrong_words(), 0u);
    }
} // namespace ConcurrentReplayTests
