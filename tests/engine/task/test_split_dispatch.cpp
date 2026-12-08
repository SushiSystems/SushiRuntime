/**************************************************************************/
/* test_split_dispatch.cpp                                                */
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
 * @file test_split_dispatch.cpp
 * @brief Tests dispatch_split(): parts run at once on their devices and the node's one event joins them.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <array>
#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/machine/local_part_kernels.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/machine/part_kernels.hpp>
#include <SushiRuntime/memory/residency_directory.hpp>
#include <SushiRuntime/task/handle_location.hpp>
#include <SushiRuntime/task/queue_part_runner.hpp>
#include <SushiRuntime/task/split_dispatch.hpp>
#include <SushiRuntime/task/split_stage.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Graph;

namespace
{
    /** @brief Returns a queue on a CPU device, or nothing when the machine offers none. */
    std::optional<sycl::queue> cpu_queue()
    {
        try
        {
            return sycl::queue(sycl::cpu_selector_v);
        }
        catch (const sycl::exception&)
        {
            return std::nullopt;
        }
    }

    /** @brief Returns the pointers of @p operands, in position order. */
    std::vector<void*> pointers_of(const BoundOperands& operands)
    {
        std::vector<void*> pointers;
        for (std::size_t position = 0; position < operands.size(); ++position)
            pointers.push_back(operands.untyped(position));
        return pointers;
    }

    /** @brief Runs dispatch_split() through a QueuePartRunner over @p kernels and @p queue_of. */
    template <typename QueueOf>
    Result<sycl::event> dispatch_on(const NodeSplit& split, span<const SplitDispatchPart> parts,
                                    span<const sycl::event> dependencies, KernelPointers* pointers,
                                    const PartKernels& kernels, QueueOf queue_of,
                                    SplitStage stage = SplitStage::PartsAndJoin, PartSubmissions* submitted = nullptr)
    {
        QueuePartRunner runner(kernels, queue_of);
        return dispatch_split(split, parts, dependencies, pointers, runner, stage, submitted);
    }

    /** @brief The operation the tests register as the part kernel. */
    constexpr OperationID K_PART = "split_dispatch.part"_op;

    /** @brief The operation the tests register as the fold. */
    constexpr OperationID K_FOLD = "split_dispatch.fold"_op;

    /** @brief Returns a split of extent run by K_PART, folded by K_FOLD when fold is set. */
    NodeSplit split_of(std::uint64_t extent, bool fold)
    {
        NodeSplit split;
        split.extent = extent;
        split.operation = K_PART;
        if (fold)
            split.join = SplitJoin{JoinKind::Fold, K_FOLD};
        return split;
    }

    /** @brief Opens once and lets every host step that waits on it run. */
    class Gate final
    {
        public:
            /** @brief Lets the waiting steps run. */
            void open() noexcept
            {
                open_.store(true, std::memory_order_release);
            }

            /** @brief Returns once the gate is open; the size's timeout ends a test that never opens it. */
            void pass() noexcept
            {
                reached_.store(true, std::memory_order_release);
                while (!open_.load(std::memory_order_acquire))
                    std::this_thread::yield();
            }

            /** @brief Returns whether a step has reached the gate. */
            [[nodiscard]] bool is_reached() const noexcept
            {
                return reached_.load(std::memory_order_acquire);
            }

        private:
            std::atomic<bool> open_{false};    /**< Whether the gate is open. */
            std::atomic<bool> reached_{false}; /**< Whether a step has reached the gate. */
    };

    /** @brief Submits a host step that passes the gate and then calls done, and returns its event. */
    template <typename Done>
    sycl::event gated_step(sycl::queue& queue, span<const sycl::event> dependencies, Gate& gate, Done done)
    {
        const std::vector<sycl::event> after(dependencies.begin(), dependencies.end());
        return queue.submit([&](sycl::handler& handler)
        {
            handler.depends_on(after);
            const auto step = [&gate, done]()
            {
                gate.pass();
                done();
            };
#if defined(__ACPP__) || defined(__HIPSYCL__)
            handler.AdaptiveCpp_enqueue_custom_operation([step](auto&&) { step(); });
#else
            handler.host_task(step);
#endif
        });
    }

    /** @brief Appends entries to a log from several threads. */
    class Log final
    {
        public:
            /** @brief Appends entry. */
            void add(std::string entry)
            {
                std::lock_guard<std::mutex> lock(mutex_);
                entries_.push_back(std::move(entry));
            }

            /** @brief Returns the entries so far. */
            [[nodiscard]] std::vector<std::string> entries()
            {
                std::lock_guard<std::mutex> lock(mutex_);
                return entries_;
            }

            /** @brief Returns once @p count entries are in; the size's timeout ends a test that never gets them. */
            void wait_for(std::size_t count)
            {
                while (entries().size() < count)
                    std::this_thread::yield();
            }

            /** @brief Returns once the log holds @p count entries or @p gate is reached. */
            void wait_for(std::size_t count, const Gate& gate)
            {
                while (entries().size() < count && !gate.is_reached())
                    std::this_thread::yield();
            }

        private:
            std::mutex mutex_;                 /**< Guards entries_. */
            std::vector<std::string> entries_; /**< The entries in arrival order. */
    };

    /** @brief Returns whether @p event has completed, without waiting on it. */
    bool has_completed(const sycl::event& event)
    {
        return event.get_info<sycl::info::event::command_execution_status>() ==
               sycl::info::event_command_status::complete;
    }

    /** @brief Fails the part of one index with an error and submits every other part as nothing. */
    class FailingPartKernels final : public PartKernels
    {
        public:
            /** @brief Builds kernels that fail the part of index @p failing. */
            explicit FailingPartKernels(std::size_t failing) : failing_(failing)
            {

            }

            /** @brief Answers KernelFailed for the failing part, and a complete event for every other. */
            [[nodiscard]] Result<sycl::event> submit(OperationID, span<const std::uint64_t>, const SplitPart& part,
                                                     sycl::queue&, span<const sycl::event>, BoundOperands) const override
            {
                ++submits_;
                if (part.index == failing_)
                    return make_error(Error{ErrorCode::KernelFailed, "the part failed"});
                return sycl::event();
            }

            /** @brief Returns how many parts were handed to submit(). */
            [[nodiscard]] std::size_t submits() const noexcept
            {
                return submits_;
            }

        private:
            std::size_t failing_;             /**< The index of the part that fails. */
            mutable std::size_t submits_ = 0; /**< The parts handed to submit(). */
    };

    /** @brief Records what one slice call received. */
    struct SliceCall
    {
        SplitPart part;                /**< The part. */
        sycl::queue* queue = nullptr;  /**< The queue it received. */
        std::vector<void*> pointers;   /**< The pointers it received, copied. */
    };

    /** @brief Tests that each part receives its device's queue and the pointers bound on that device. */
    TEST(Medium_SplitDispatch, EachPartRunsOnItsDeviceWithThePointersBoundThere)
    {
        std::optional<sycl::queue> first = cpu_queue();
        std::optional<sycl::queue> second = cpu_queue();
        if (!first || !second)
            GTEST_SKIP() << "No CPU device.";
        Internal::Memory::ResidencyDirectory directory(0);
        int home = 1;
        int copy = 2;
        const MintOutcome minted = directory.mint(HandleKind::Buffer, HandleFlags::None);
        ASSERT_EQ(minted.status, HandleStatus::Ok);
        ASSERT_EQ(directory.set_instance(minted.handle, device_memory_space(0), &home), HandleStatus::Ok);
        ASSERT_EQ(directory.set_instance(minted.handle, device_memory_space(1), &copy), HandleStatus::Ok);
        KernelPointers pointers({KernelPointerSlot{minted.handle, &home, 0}}, directory);

        std::vector<SliceCall> calls;
        LocalPartKernels kernels;
        kernels.register_kernel(K_PART, [&calls](const SplitPart& part, span<const std::uint64_t>, sycl::queue& queue,
                                                 span<const sycl::event>, BoundOperands bound)
        {
            calls.push_back(SliceCall{part, &queue, pointers_of(bound)});
            return sycl::event();
        });
        const NodeSplit split = split_of(10, false);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 6, 0, 2}},
            {PartExecutor(LocalQueue{1}), SplitPart{0, 6, 10, 1, 2}}};
        const auto queue_of = [&](std::size_t device) -> sycl::queue& { return device == 0 ? *first : *second; };

        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                          span<const sycl::event>(), &pointers, kernels, queue_of)
                               .value();
        done.wait();

        ASSERT_EQ(calls.size(), 2u);
        EXPECT_EQ(calls[0].part, parts[0].part);
        EXPECT_EQ(calls[0].queue, &*first);
        EXPECT_EQ(calls[0].pointers, std::vector<void*>{&home});
        EXPECT_EQ(calls[1].part, parts[1].part);
        EXPECT_EQ(calls[1].queue, &*second);
        EXPECT_EQ(calls[1].pointers, std::vector<void*>{&copy});
    }

    /** @brief Tests that a node with no pointers gives each slice an empty table. */
    TEST(Medium_SplitDispatch, ANodeWithNoPointersGivesAnEmptyTable)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        std::vector<std::size_t> sizes;
        LocalPartKernels kernels;
        kernels.register_kernel(K_PART, [&sizes](const SplitPart&, span<const std::uint64_t>, sycl::queue&,
                                                 span<const sycl::event>, BoundOperands bound)
        {
            sizes.push_back(bound.size());
            return sycl::event();
        });
        const NodeSplit split = split_of(4, false);
        const std::vector<SplitDispatchPart> parts = {{PartExecutor(LocalQueue{0}), SplitPart{0, 0, 4, 0, 1}}};

        (void)dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()), span<const sycl::event>(),
                             nullptr, kernels, [&](std::size_t) -> sycl::queue& { return *queue; });

        EXPECT_EQ(sizes, std::vector<std::size_t>{0});
    }

    /** @brief Tests that a local part receives all K_MAX_SPLIT_PARAMETERS words of its split, in order. */
    TEST(Medium_SplitDispatch, ALocalPartReceivesEveryParameterWordOfASplitAtItsCap)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        std::vector<std::uint64_t> seen;
        LocalPartKernels kernels;
        kernels.register_kernel(K_PART, [&seen](const SplitPart&, span<const std::uint64_t> parameters, sycl::queue&,
                                                span<const sycl::event>, BoundOperands)
        {
            seen.assign(parameters.begin(), parameters.end());
            return sycl::event();
        });
        NodeSplit split = split_of(4, false);
        split.parameters = {101, 102, 103, 104, 105, 106, 107, 108, 109, 110, 111, 112, 113, 114, 115, 116,
                            117, 118, 119, 120, 121, 122, 123, 124, 125, 126, 127, 128, 129, 130, 131, 132};
        ASSERT_EQ(split.parameters.size(), K_MAX_SPLIT_PARAMETERS);
        const std::vector<SplitDispatchPart> parts = {{PartExecutor(LocalQueue{0}), SplitPart{0, 0, 4, 0, 1}}};

        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                       span<const sycl::event>(), nullptr, kernels,
                                       [&](std::size_t) -> sycl::queue& { return *queue; })
                               .value();
        done.wait();

        EXPECT_EQ(seen, split.parameters);
    }

    /** @brief Tests that dispatch returns while every part is still held, having submitted each. */
    TEST(Medium_SplitDispatch, DispatchReturnsBeforeAnyPartCompletes)
    {
        std::optional<sycl::queue> first = cpu_queue();
        std::optional<sycl::queue> second = cpu_queue();
        if (!first || !second)
            GTEST_SKIP() << "No CPU device.";
        Gate gate;
        Log log;
        LocalPartKernels kernels;
        kernels.register_kernel(K_PART, [&gate, &log](const SplitPart& part, span<const std::uint64_t>,
                                                      sycl::queue& queue, span<const sycl::event> dependencies,
                                                      BoundOperands)
        {
            const std::string index = std::to_string(part.index);
            log.add("submit " + index);
            return gated_step(queue, dependencies, gate, [&log, index] { log.add("complete " + index); });
        });
        // The fold ends after the parts, so the node's event outlives every step that logs.
        kernels.register_kernel(K_FOLD, [&gate](const SplitPart&, span<const std::uint64_t>, sycl::queue& queue,
                                                span<const sycl::event> dependencies, BoundOperands)
        {
            return gated_step(queue, dependencies, gate, [] {});
        });
        const NodeSplit split = split_of(3, true);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 1, 0, 3}},
            {PartExecutor(LocalQueue{1}), SplitPart{0, 1, 2, 1, 3}},
            {PartExecutor(LocalQueue{0}), SplitPart{0, 2, 3, 2, 3}}};
        const auto queue_of = [&](std::size_t device) -> sycl::queue& { return device == 0 ? *first : *second; };

        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                          span<const sycl::event>(), nullptr, kernels, queue_of)
                               .value();

        EXPECT_EQ(log.entries(), (std::vector<std::string>{"submit 0", "submit 1", "submit 2"}));
        gate.open();
        done.wait();
    }

    /** @brief Tests that the node's event of a split with no join completes only once every part has. */
    TEST(Medium_SplitDispatch, ANoneJoinEventWaitsOnEveryPart)
    {
        std::optional<sycl::queue> first = cpu_queue();
        std::optional<sycl::queue> second = cpu_queue();
        if (!first || !second)
            GTEST_SKIP() << "No CPU device.";
        std::array<Gate, 3> gates;
        Log log;
        LocalPartKernels kernels;
        kernels.register_kernel(K_PART, [&gates, &log](const SplitPart& part, span<const std::uint64_t>,
                                                       sycl::queue& queue, span<const sycl::event> dependencies,
                                                       BoundOperands)
        {
            const std::string index = std::to_string(part.index);
            return gated_step(queue, dependencies, gates[part.index], [&log, index] { log.add("complete " + index); });
        });
        const NodeSplit split = split_of(3, false);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 1, 0, 3}},
            {PartExecutor(LocalQueue{1}), SplitPart{0, 1, 2, 1, 3}},
            {PartExecutor(LocalQueue{0}), SplitPart{0, 2, 3, 2, 3}}};
        const auto queue_of = [&](std::size_t device) -> sycl::queue& { return device == 0 ? *first : *second; };
        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                          span<const sycl::event>(), nullptr, kernels, queue_of)
                               .value();

        // Host steps may share one thread, so the held part may stop the others behind it.
        gates[0].open();
        gates[1].open();
        log.wait_for(2, gates[2]);
        const bool completed_with_a_part_held = has_completed(done);
        gates[2].open();
        done.wait();

        EXPECT_FALSE(completed_with_a_part_held);
        const std::vector<std::string> entries = log.entries();
        EXPECT_EQ(entries.size(), 3u);
        EXPECT_EQ(entries.back(), "complete 2");
    }

    /** @brief Tests that the fold runs once, over the whole range, after every part, and reads the partials in range order. */
    TEST(Medium_SplitDispatch, AFoldRunsOnceAfterEveryPartAndReadsThePartialsInRangeOrder)
    {
        std::optional<sycl::queue> first = cpu_queue();
        std::optional<sycl::queue> second = cpu_queue();
        if (!first || !second)
            GTEST_SKIP() << "No CPU device.";
        constexpr std::uint64_t K_GRAIN = 2;
        std::array<std::uint64_t, 3> partials{};
        Internal::Memory::ResidencyDirectory directory(0);
        const MintOutcome minted = directory.mint(HandleKind::Buffer, HandleFlags::None);
        ASSERT_EQ(minted.status, HandleStatus::Ok);
        ASSERT_EQ(directory.set_instance(minted.handle, device_memory_space(0), partials.data()), HandleStatus::Ok);
        ASSERT_EQ(directory.set_instance(minted.handle, device_memory_space(1), partials.data()), HandleStatus::Ok);
        KernelPointers pointers({KernelPointerSlot{minted.handle, partials.data(), 0}}, directory);

        Gate gate;
        Log log;
        std::vector<SplitPart> folds;
        std::vector<std::uint64_t> read;
        LocalPartKernels kernels;
        kernels.register_kernel(K_PART, [&gate, &log](const SplitPart& part, span<const std::uint64_t>,
                                                      sycl::queue& queue, span<const sycl::event> dependencies,
                                                      BoundOperands bound)
        {
            std::uint64_t* const partial = static_cast<std::uint64_t*>(bound.untyped(0)) + part.begin / K_GRAIN;
            const std::uint64_t value = part.begin * 10 + part.end;
            return gated_step(queue, dependencies, gate, [&log, partial, value]
            {
                *partial = value;
                log.add("part");
            });
        });
        Gate open_gate;
        open_gate.open();
        kernels.register_kernel(K_FOLD, [&folds, &read, &log, &open_gate](const SplitPart& part, span<const std::uint64_t>,
                                                              sycl::queue& queue, span<const sycl::event> dependencies,
                                                              BoundOperands bound)
        {
            folds.push_back(part);
            const std::uint64_t* const partial = static_cast<const std::uint64_t*>(bound.untyped(0));
            const std::size_t count = static_cast<std::size_t>(part.end / K_GRAIN);
            return gated_step(queue, dependencies, open_gate, [&read, &log, partial, count]
            {
                read.assign(partial, partial + count);
                log.add("fold");
            });
        });
        NodeSplit split = split_of(6, true);
        split.grain = K_GRAIN;
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 2, 0, 3}},
            {PartExecutor(LocalQueue{1}), SplitPart{0, 2, 4, 1, 3}},
            {PartExecutor(LocalQueue{0}), SplitPart{0, 4, 6, 2, 3}}};
        const auto queue_of = [&](std::size_t device) -> sycl::queue& { return device == 0 ? *first : *second; };

        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                          span<const sycl::event>(), &pointers, kernels, queue_of)
                               .value();
        gate.open();
        done.wait();

        EXPECT_EQ(folds, (std::vector<SplitPart>{SplitPart{0, 0, 6, 0, 1}}));
        EXPECT_EQ(log.entries(), (std::vector<std::string>{"part", "part", "part", "fold"}));
        EXPECT_EQ(read, (std::vector<std::uint64_t>{2, 24, 46}));
    }

    /** @brief Tests that a part not cut on the grain is refused before any part is submitted. */
    TEST(Medium_SplitDispatch, APartOffTheGrainIsRefused)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        const FailingPartKernels kernels(99);
        NodeSplit split = split_of(6, false);
        split.grain = 4;
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 3, 0, 2}},
            {PartExecutor(LocalQueue{0}), SplitPart{0, 3, 6, 1, 2}}};

        const Result<sycl::event> done =
            dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()), span<const sycl::event>(),
                           nullptr, kernels, [&](std::size_t) -> sycl::queue& { return *queue; });

        ASSERT_FALSE(done.has_value());
        EXPECT_EQ(done.error().code, ErrorCode::InvalidArgument);
        EXPECT_EQ(kernels.submits(), 0u);
    }

    /** @brief Tests that a part placed on a worker's device is refused before any part is submitted. */
    TEST(Medium_SplitDispatch, APartOnAWorkerDeviceIsRefusedBeforeAnySubmit)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        const FailingPartKernels kernels(99);
        const NodeSplit split = split_of(6, false);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 3, 0, 2}},
            {PartExecutor(WorkerDevice{1, DeviceKey{}}), SplitPart{0, 3, 6, 1, 2}}};

        const Result<sycl::event> done =
            dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()), span<const sycl::event>(),
                           nullptr, kernels, [&](std::size_t) -> sycl::queue& { return *queue; });

        ASSERT_FALSE(done.has_value());
        EXPECT_EQ(done.error().code, ErrorCode::InvalidArgument);
        EXPECT_EQ(kernels.submits(), 0u);
    }

    /** @brief Tests that a part whose submit fails fails the node with that part's error. */
    TEST(Medium_SplitDispatch, AFailingPartFailsTheNode)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        const FailingPartKernels kernels(1);
        const NodeSplit split = split_of(3, false);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 1, 0, 3}},
            {PartExecutor(LocalQueue{0}), SplitPart{0, 1, 2, 1, 3}},
            {PartExecutor(LocalQueue{0}), SplitPart{0, 2, 3, 2, 3}}};

        const Result<sycl::event> done =
            dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()), span<const sycl::event>(),
                           nullptr, kernels, [&](std::size_t) -> sycl::queue& { return *queue; });

        ASSERT_FALSE(done.has_value());
        EXPECT_EQ(done.error().code, ErrorCode::KernelFailed);
        EXPECT_EQ(kernels.submits(), 2u);
    }

    /** @brief Tests that a part waits on the events it is given before it runs. */
    TEST(Medium_SplitDispatch, APartRunsAfterItsDependencies)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        Gate producer_gate;
        Gate open_gate;
        open_gate.open();
        Log log;
        const sycl::event producer = gated_step(*queue, span<const sycl::event>(), producer_gate,
                                                [&log] { log.add("producer"); });
        LocalPartKernels kernels;
        kernels.register_kernel(K_PART, [&open_gate, &log](const SplitPart&, span<const std::uint64_t>, sycl::queue& on,
                                                           span<const sycl::event> dependencies, BoundOperands)
        {
            return gated_step(on, dependencies, open_gate, [&log] { log.add("part"); });
        });
        const NodeSplit split = split_of(1, false);
        const std::vector<SplitDispatchPart> parts = {{PartExecutor(LocalQueue{0}), SplitPart{0, 0, 1, 0, 1}}};

        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                          span<const sycl::event>(&producer, 1), nullptr, kernels,
                                          [&](std::size_t) -> sycl::queue& { return *queue; })
                               .value();
        producer_gate.open();
        done.wait();

        EXPECT_EQ(log.entries(), (std::vector<std::string>{"producer", "part"}));
    }

    /** @brief Tests that the node's event does not wait on unrelated work in flight on the parts' queue. */
    TEST(Medium_SplitDispatch, TheNodeEventDoesNotWaitOnUnrelatedWorkOnThePartsQueue)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        Gate unrelated_gate;
        std::atomic<bool> unrelated_done{false};
        const sycl::event unrelated = gated_step(*queue, span<const sycl::event>(), unrelated_gate,
                                                 [&unrelated_done] { unrelated_done.store(true); });
        LocalPartKernels kernels;
        kernels.register_kernel(K_PART, [](const SplitPart&, span<const std::uint64_t>, sycl::queue& on,
                                           span<const sycl::event> dependencies, BoundOperands)
        {
            const std::vector<sycl::event> after(dependencies.begin(), dependencies.end());
            return on.submit([&](sycl::handler& handler)
            {
                handler.depends_on(after);
                handler.single_task([] {});
            });
        });
        const NodeSplit split = split_of(2, false);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 1, 0, 2}},
            {PartExecutor(LocalQueue{0}), SplitPart{0, 1, 2, 1, 2}}};

        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                          span<const sycl::event>(), nullptr, kernels,
                                          [&](std::size_t) -> sycl::queue& { return *queue; })
                               .value();
        done.wait();

        EXPECT_FALSE(unrelated_done.load());
        unrelated_gate.open();
        sycl::event finished = unrelated;
        finished.wait();
        EXPECT_TRUE(unrelated_done.load());
    }

    /** @brief Tests that an operation with no registered kernel is refused. */
    TEST(Medium_SplitDispatch, AnUnregisteredOperationIsRefused)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        const LocalPartKernels kernels;
        const NodeSplit split = split_of(2, false);
        const std::vector<SplitDispatchPart> parts = {{PartExecutor(LocalQueue{0}), SplitPart{0, 0, 2, 0, 1}}};

        const Result<sycl::event> done =
            dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()), span<const sycl::event>(),
                           nullptr, kernels, [&](std::size_t) -> sycl::queue& { return *queue; });

        ASSERT_FALSE(done.has_value());
        EXPECT_EQ(done.error().code, ErrorCode::InvalidArgument);
    }

    /** @brief Returns kernels whose part and fold append their name and range to @p calls and submit nothing. */
    LocalPartKernels naming_kernels(std::vector<std::string>& calls)
    {
        LocalPartKernels kernels;
        kernels.register_kernel(K_PART, [&calls](const SplitPart& part, span<const std::uint64_t>, sycl::queue&,
                                                 span<const sycl::event>, BoundOperands)
        {
            calls.push_back("part " + std::to_string(part.begin) + "-" + std::to_string(part.end));
            return sycl::event();
        });
        kernels.register_kernel(K_FOLD, [&calls](const SplitPart& part, span<const std::uint64_t>, sycl::queue&,
                                                 span<const sycl::event>, BoundOperands)
        {
            calls.push_back("fold " + std::to_string(part.begin) + "-" + std::to_string(part.end));
            return sycl::event();
        });
        return kernels;
    }

    /** @brief Tests that the submissions hold every part with its device, range and submit time, and never the fold. */
    TEST(Medium_SplitDispatch, TheSubmissionsHoldEveryPartAndNeverTheFold)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        std::vector<std::string> calls;
        const LocalPartKernels kernels = naming_kernels(calls);
        const NodeSplit split = split_of(3, true);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 1, 0, 2}},
            {PartExecutor(LocalQueue{1}), SplitPart{0, 1, 3, 1, 2}}};
        std::uint64_t now = 100;
        PartSubmissions submitted;
        submitted.steady_now = [&now]() { return now++; };

        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                          span<const sycl::event>(), nullptr, kernels,
                                          [&](std::size_t) -> sycl::queue& { return *queue; },
                                          SplitStage::PartsAndJoin, &submitted)
                               .value();
        done.wait();

        EXPECT_EQ(calls, (std::vector<std::string>{"part 0-1", "part 1-3", "fold 0-3"}));
        ASSERT_EQ(submitted.parts.size(), 2U);
        EXPECT_EQ(submitted.parts[0].executor, PartExecutor(LocalQueue{0}));
        EXPECT_EQ(submitted.parts[0].part, parts[0].part);
        EXPECT_EQ(submitted.parts[0].submit_ns, 100U);
        EXPECT_EQ(submitted.parts[1].executor, PartExecutor(LocalQueue{1}));
        EXPECT_EQ(submitted.parts[1].part, parts[1].part);
        EXPECT_EQ(submitted.parts[1].submit_ns, 101U);
    }

    /** @brief Tests that the parts stage of a folding split submits its parts and no fold. */
    TEST(Medium_SplitDispatch, ThePartsStageSubmitsNoFold)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        std::vector<std::string> calls;
        const LocalPartKernels kernels = naming_kernels(calls);
        const NodeSplit split = split_of(3, true);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 1, 0, 2}},
            {PartExecutor(LocalQueue{0}), SplitPart{0, 1, 3, 1, 2}}};

        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                          span<const sycl::event>(), nullptr, kernels,
                                          [&](std::size_t) -> sycl::queue& { return *queue; }, SplitStage::Parts)
                               .value();
        done.wait();

        EXPECT_EQ(calls, (std::vector<std::string>{"part 0-1", "part 1-3"}));
    }

    /** @brief Tests that the join stage submits the fold alone over the whole axis and records no part. */
    TEST(Medium_SplitDispatch, TheJoinStageSubmitsTheFoldAloneAndRecordsNoPart)
    {
        std::optional<sycl::queue> queue = cpu_queue();
        if (!queue)
            GTEST_SKIP() << "No CPU device.";
        std::vector<std::string> calls;
        const LocalPartKernels kernels = naming_kernels(calls);
        const NodeSplit split = split_of(3, true);
        const std::vector<SplitDispatchPart> fold = {{PartExecutor(LocalQueue{1}), SplitPart{0, 0, 3, 0, 1}}};
        PartSubmissions submitted;
        submitted.steady_now = []() { return std::uint64_t{1}; };

        sycl::event done = dispatch_on(split, span<const SplitDispatchPart>(fold.data(), fold.size()),
                                          span<const sycl::event>(), nullptr, kernels,
                                          [&](std::size_t) -> sycl::queue& { return *queue; }, SplitStage::Join,
                                          &submitted)
                               .value();
        done.wait();

        EXPECT_EQ(calls, (std::vector<std::string>{"fold 0-3"}));
        EXPECT_TRUE(submitted.parts.empty());
    }
    /** @brief Records every command handed to it and reaches every executor, local or a worker's. */
    class RecordingPartRunner final : public PartRunner
    {
        public:
            /** @brief Reaches every executor. */
            [[nodiscard]] Result<void> reaches(const PartExecutor&) const override
            {
                return {};
            }

            /** @brief Records @p order and returns a complete event, or a counted start for a worker's device. */
            [[nodiscard]] Result<PartStart> run(const PartOrder& order) override
            {
                orders.push_back(order);
                if (counts_workers && order.executor.worker() != nullptr)
                    return PartStart::counted();
                return PartStart::on_event(sycl::event());
            }

            /** @brief Counts the join and returns a complete event. */
            [[nodiscard]] Result<sycl::event> join(const PartExecutor&, span<const sycl::event>) override
            {
                ++joins;
                return sycl::event();
            }

            std::vector<PartOrder> orders; /**< Every order run() received, in call order. */
            std::size_t joins = 0;         /**< The calls to join(). */
            bool counts_workers = false;   /**< Whether a worker's part answers PartStart::counted(). */
    };

    /** @brief Tests that a local part, a worker's part and the fold all reach their executor through the runner. */
    TEST(Small_SplitDispatch, LocalAndRemotePartsGoThroughTheOneRunner)
    {
        RecordingPartRunner runner;
        const NodeSplit split = split_of(6, true);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 3, 0, 2}},
            {PartExecutor(WorkerDevice{1, DeviceKey{}}), SplitPart{0, 3, 6, 1, 2}}};

        const Result<sycl::event> done = dispatch_split(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                                        span<const sycl::event>(), nullptr, runner);

        ASSERT_TRUE(done.has_value());
        ASSERT_EQ(runner.orders.size(), 3u);
        EXPECT_NE(runner.orders[0].executor.local(), nullptr);
        EXPECT_EQ(runner.orders[0].operation, K_PART);
        EXPECT_NE(runner.orders[1].executor.worker(), nullptr);
        EXPECT_EQ(runner.orders[1].part.begin, 3u);
        EXPECT_EQ(runner.orders[2].operation, K_FOLD);
        EXPECT_EQ(runner.joins, 0u);
    }

    /** @brief Tests that a part whose end is counted leaves no event to join and is not recorded as submitted. */
    TEST(Small_SplitDispatch, ACountedPartIsNotJoinedAndNotRecorded)
    {
        RecordingPartRunner runner;
        runner.counts_workers = true;
        const NodeSplit split = split_of(6, false);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 3, 0, 2}},
            {PartExecutor(WorkerDevice{1, DeviceKey{}}), SplitPart{0, 3, 6, 1, 2}}};
        PartSubmissions submitted;

        const Result<sycl::event> done = dispatch_split(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                                        span<const sycl::event>(), nullptr, runner, SplitStage::Parts,
                                                        &submitted);

        ASSERT_TRUE(done.has_value());
        EXPECT_EQ(runner.joins, 1u);
        ASSERT_EQ(submitted.parts.size(), 1u);
        EXPECT_NE(submitted.parts[0].executor.local(), nullptr);
    }

    /** @brief Tests that a folding dispatch whose part is counted is refused, since its fold cannot follow there. */
    TEST(Small_SplitDispatch, AFoldInTheSameDispatchAsACountedPartIsRefused)
    {
        RecordingPartRunner runner;
        runner.counts_workers = true;
        const NodeSplit split = split_of(6, true);
        const std::vector<SplitDispatchPart> parts = {
            {PartExecutor(LocalQueue{0}), SplitPart{0, 0, 3, 0, 2}},
            {PartExecutor(WorkerDevice{1, DeviceKey{}}), SplitPart{0, 3, 6, 1, 2}}};

        const Result<sycl::event> done = dispatch_split(split, span<const SplitDispatchPart>(parts.data(), parts.size()),
                                                        span<const sycl::event>(), nullptr, runner);

        ASSERT_FALSE(done.has_value());
        EXPECT_EQ(done.error().code, ErrorCode::InvalidArgument);
    }
} // namespace
