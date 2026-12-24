/**************************************************************************/
/* benchmark_event_wait.cpp                                               */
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
 * @file benchmark_event_wait.cpp
 * @brief Measures the library's wait for a kernel of a CPU device beside the event's own wait.
 * @see tests/foundation/sycl/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <array>
#include <chrono>
#include <cstddef>
#include <future>
#include <optional>
#include <utility>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/measurement/measurement.hpp>
#include <SushiRuntime/sycl/event_wait.hpp>
#include <SushiRuntime/usm_guard/usm_shared.hpp>

using namespace SushiRuntime;
using SushiRuntime::Test::MeasurementLabel;
using SushiRuntime::Test::USMShared;

namespace
{
    using Clock = std::chrono::steady_clock;

    /** @brief Counts the samples of a case taken before the timed ones. */
    constexpr std::size_t K_WARM_UP_SAMPLES = 3;

    /** @brief Counts the timed samples of a case. */
    constexpr std::size_t K_TIMED_SAMPLES = 15;

    /** @brief Counts the work-items of a group. */
    constexpr std::size_t K_GROUP_ITEMS = 64;

    /** @brief Counts the work-items of a kernel: 192 groups, several for each processor. */
    constexpr std::size_t K_ITEMS = 192 * K_GROUP_ITEMS;

    /** @brief Counts the kernels the threads of a sample share. */
    constexpr std::size_t K_SHARED_KERNELS = 12;

    /** @brief Counts the steps of each of the shared kernels, about 5 ms on twelve processors. */
    constexpr std::size_t K_SHARED_STEPS = 100000;

    /** @brief Names one way to wait for an event. */
    struct NamedWait
    {
        const char* name;                  /**< The case its measurement line names. */
        void (*until_ended)(sycl::event&); /**< Returns once the event is complete. */
    };

    /** @brief Holds the two waits a benchmark compares. */
    constexpr std::array<NamedWait, 2> K_WAITS{{
        {"event_wait", [](sycl::event& event) { event.wait(); }},
        {"library_wait", [](sycl::event& event) { Internal::SYCL::wait(event); }},
    }};

    /** @brief Moves each number towards 1 by @p steps steps of a recurrence. */
    sycl::event submit_steps(sycl::queue& queue, float* numbers, std::size_t steps)
    {
        return queue.parallel_for(sycl::nd_range<1>(K_ITEMS, K_GROUP_ITEMS),
                                  [numbers, steps](sycl::nd_item<1> item)
        {
            float number = numbers[item.get_global_id(0)];
            for (std::size_t step = 0; step < steps; ++step)
                number = number * 0.999F + 0.001F;
            numbers[item.get_global_id(0)] = number;
        });
    }

    /** @brief Returns the microseconds @p work takes. */
    template <typename Work>
    [[nodiscard]] double microseconds_of(Work&& work)
    {
        const Clock::time_point begin = Clock::now();
        std::forward<Work>(work)();
        return std::chrono::duration<double, std::micro>(Clock::now() - begin).count();
    }

    /** @brief Prints the microseconds of a case. */
    void report(const char* case_name, std::size_t threads, std::size_t steps,
                std::vector<double> samples)
    {
        MeasurementLabel label;
        label.benchmark = "event_wait";
        label.case_name = case_name;
        label.unit = "us";
        label.worker_count = threads;
        label.problem_size = steps;
        SushiRuntime::Test::print_measurement(label,
                                              SushiRuntime::Test::summarize(std::move(samples)));
    }

    /** @brief Gives each benchmark a queue on a CPU device; skips it where SYCL reports none. */
    class Benchmark_EventWait : public ::testing::Test
    {
        protected:
            void SetUp() override
            {
                const std::vector<sycl::device> devices =
                    sycl::device::get_devices(sycl::info::device_type::cpu);
                if (devices.empty())
                    GTEST_SKIP() << "SYCL reports no CPU device.";
                queue_.emplace(devices.front());
            }

            /** @brief Returns the queue every kernel goes to. */
            [[nodiscard]] sycl::queue& queue()
            {
                return *queue_;
            }

        private:
            std::optional<sycl::queue> queue_; /**< Empty only in a case SetUp() skips. */
    };

    /** @brief Submits @p kernels kernels, each over numbers of its own, and waits for each. */
    void run_kernels(sycl::queue queue, float* numbers, std::size_t kernels)
    {
        std::vector<sycl::event> submitted;
        for (std::size_t kernel = 0; kernel < kernels; ++kernel)
            submitted.push_back(submit_steps(queue, numbers + kernel * K_ITEMS, K_SHARED_STEPS));
        Internal::SYCL::wait(submitted);
    }

    /** @brief Splits the shared kernels evenly among @p threads threads and joins them. */
    void run_shared_kernels(sycl::queue& queue, float* numbers, std::size_t threads)
    {
        const std::size_t share = K_SHARED_KERNELS / threads;
        std::vector<std::future<void>> running;
        for (std::size_t thread = 0; thread < threads; ++thread)
            running.push_back(std::async(std::launch::async, run_kernels, queue,
                                         numbers + thread * share * K_ITEMS, share));
        for (std::future<void>& thread : running)
            thread.get();
    }
} // namespace

/** @brief Measures a kernel from its submission until each wait returns, by kernel length. */
TEST_F(Benchmark_EventWait, AKernelUnderEachWait)
{
    USMShared<float> numbers(queue(), K_ITEMS);
    std::fill_n(numbers.get(), K_ITEMS, 0.0F);
    for (const std::size_t steps : {std::size_t{1000}, std::size_t{10000}, std::size_t{100000}})
    {
        std::array<std::vector<double>, K_WAITS.size()> samples;
        for (std::size_t sample = 0; sample < K_WARM_UP_SAMPLES + K_TIMED_SAMPLES; ++sample)
            for (std::size_t turn = 0; turn < K_WAITS.size(); ++turn)
            {
                const std::size_t index = (sample + turn) % K_WAITS.size();
                const double spent = microseconds_of([&]
                {
                    sycl::event ended = submit_steps(queue(), numbers.get(), steps);
                    K_WAITS[index].until_ended(ended);
                });
                if (sample >= K_WARM_UP_SAMPLES)
                    samples[index].push_back(spent);
            }
        for (std::size_t index = 0; index < K_WAITS.size(); ++index)
            report(K_WAITS[index].name, 1, steps, std::move(samples[index]));
    }
    EXPECT_NEAR(numbers[K_ITEMS - 1], 1.0F, 1e-3F);
}

/** @brief Measures twelve kernels whose ends 1, 4 and 12 threads wait for at once. */
TEST_F(Benchmark_EventWait, SharedKernelsByWaitingThreads)
{
    USMShared<float> numbers(queue(), K_SHARED_KERNELS * K_ITEMS);
    std::fill_n(numbers.get(), K_SHARED_KERNELS * K_ITEMS, 0.0F);
    for (const std::size_t threads : {std::size_t{1}, std::size_t{4}, K_SHARED_KERNELS})
    {
        std::vector<double> samples;
        for (std::size_t sample = 0; sample < K_WARM_UP_SAMPLES + K_TIMED_SAMPLES; ++sample)
        {
            const double spent = microseconds_of(
                [&] { run_shared_kernels(queue(), numbers.get(), threads); });
            if (sample >= K_WARM_UP_SAMPLES)
                samples.push_back(spent);
        }
        report("shared_kernels", threads, K_SHARED_STEPS, std::move(samples));
    }
    EXPECT_NEAR(numbers[K_SHARED_KERNELS * K_ITEMS - 1], 1.0F, 1e-3F);
}
