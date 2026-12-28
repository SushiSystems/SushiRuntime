/**************************************************************************/
/* step_run.hpp                                                           */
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
 * @file step_run.hpp
 * @brief Declares the calls a step driver makes into the library to run a built plan.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <SushiRuntime/api/detail/before_step_hooks.hpp>
#include <SushiRuntime/api/detail/plan.hpp>
#include <SushiRuntime/api/detail/step_machinery.hpp>
#include <SushiRuntime/api/graph/run_handle.hpp>
#include <SushiRuntime/api/vocabulary/late_count.hpp>
#include <SushiRuntime/context/context_handle.hpp>
#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/report/run_report.hpp>

namespace SushiRuntime
{
    class RunPlacementPolicy;

    namespace Detail
    {
        class BatchRun;
        class GraphPartition;

        /**
         * @brief Refers to the stop test of a run without owning it or naming its type.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        class StepPredicate final
        {
            public:
                /**
                 * @brief Refers to a callable invoked as keep_going(completed_steps).
                 * @param keep_going Outlives this object; true continues the run.
                 */
                template <class KeepGoing>
                explicit StepPredicate(KeepGoing& keep_going) noexcept
                    : object_(&keep_going), call_(&StepPredicate::invoke<KeepGoing>)
                {
                }

                /** @brief Returns whether the run takes another step. */
                [[nodiscard]] bool operator()(std::size_t completed) const
                {
                    return call_(object_, completed);
                }

            private:
                /** @brief Calls the test behind object as the type it was given with. */
                template <class KeepGoing>
                static bool invoke(void* object, std::size_t completed)
                {
                    return (*static_cast<KeepGoing*>(object))(completed);
                }

                /** @brief The caller's stop test. */
                void* object_;

                /** @brief Restores the type of object_ and calls it. */
                bool (*call_)(void*, std::size_t);
        };

        /**
         * @brief Names what one graph hands the library to run its plan.
         *
         * Every pointer is borrowed for the length of one call.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        struct StepTarget
        {
            const ContextHandle* context = nullptr;         /**< Runtime the plan runs on. */
            Plan* plan = nullptr;                           /**< The built plan. */
            const StepMachinery* steps = nullptr;           /**< Per-step hooks of the nodes. */
            const BeforeStepHooks* hooks = nullptr;         /**< The caller's per-step hooks. */
            void* owner = nullptr;                          /**< The graph, handed to rearm. */
            void (*rearm)(void* owner) = nullptr;           /**< Restores the plan's run state. */
            std::size_t node_count = 0;                     /**< Nodes one step dispatches. */
            bool may_chain = false;                         /**< Whether the graph allows a chain. */
            bool may_replay = false;                        /**< Whether the graph opted into replaying its chain. */
            RunPlacementPolicy* placement = nullptr;        /**< The graph's run placement policy; null for none. */
            const GraphPartition* partition = nullptr;      /**< The graph's partition, whose session measures its runs; null for none. */
        };

        /**
         * @brief Names one graph of a batch: what it runs, for how many steps, with which counts.
         * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
         */
        struct BatchStep
        {
            StepTarget target{};                /**< The graph's plan, hooks and checks. */
            std::size_t steps = 1;              /**< Steps the graph runs; at least 1. */
            /** @brief Host counts its steps, and no others, resolve. */
            std::vector<LateCountValue> counts;
            const BatchStep* previous = nullptr; /**< The entry before it; null for the first. */
            bool follows_itself = false;        /**< Whether an earlier entry runs the same graph. */
            ExecutionLayer layer = ExecutionLayer::Scheduler; /**< The layer its steps run on. */
            std::optional<Error> failure;       /**< What a step's hooks threw; set while the batch runs. */
            std::atomic<std::uint32_t>* in_flight = nullptr; /**< The graph's count of runs cancel() reads. */
            std::size_t started = 0;            /**< Steps of the entry that started. */
            std::uint64_t first_ns = 0;         /**< Engine clock when its first step started. */
        };

        /** @brief Destroys a batch run, whose type only the library knows. */
        struct BatchRunDeleter
        {
                /** @brief Waits for the steps of @p run still in flight, then destroys it. */
                SUSHIRUNTIME_API void operator()(BatchRun* run) const noexcept;
        };

        /** @brief Owns a batch run the library made. */
        using OwnedBatchRun = std::unique_ptr<BatchRun, BatchRunDeleter>;

        /**
         * @brief Holds what a pending batch must remember from the moment it started.
         * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
         */
        struct BatchRunState
        {
            OwnedBatchRun run;                     /**< The pending run; null before a start. */
            RunCounters before{};                  /**< Scheduler counters at submit. */
            std::size_t device_to_host_before = 0; /**< Transfer counter at submit. */
            std::size_t host_to_device_before = 0; /**< Transfer counter at submit. */
        };

        /** @brief Says whether a chained run may skip the host wait between steps. */
        enum class StepSync : std::uint8_t
        {
            AtEnd,     /**< Fixed step count: submit back to back, one wait at the end. */
            EveryStep  /**< The stop test may read results: wait after every step. */
        };

        /**
         * @brief Runs steps over a built plan until the stop test ends the run, and fills the
         *        report.
         * @return Nothing, or the fault a step recorded; the report is not filled then.
         * @throws Whatever a step throws.
         */
        [[nodiscard]] SUSHIRUNTIME_API Result<void> run_steps(const StepTarget& target,
                                                              StepPredicate keep_going,
                                                              RunReport& report,
                                                              std::size_t expected_invocations,
                                                              StepSync sync);

        /**
         * @brief Submits one step to the worker pool without waiting for it.
         * @param state Receives what finish_step() needs; serial is kept.
         * @return Nothing, or why the engine did not take the step.
         */
        [[nodiscard]] SUSHIRUNTIME_API Result<void> submit_step(const StepTarget& target,
                                                                AsyncRunState& state);

        /**
         * @brief Closes out a submitted step once complete_step() returned success.
         * @param report The report to fill; reset before it is written.
         * @return Nothing, or the fault the step recorded; no State advances then.
         */
        [[nodiscard]] SUSHIRUNTIME_API Result<void> finish_step(const StepTarget& target,
                                                                const AsyncRunState& state,
                                                                RunReport& report);

        /**
         * @brief Starts every step of a batch, in list order, as one pending run: on one in-order
         *        queue where every plan allows it, else on the engine.
         * @pre batch is not empty, every graph's plan is built, and batch stays where it is until
         *      finish_batch() returns.
         * @return Nothing, or InvalidArgument for graphs of two runtimes or a value for a device
         *         count, Unsupported for an engine that only blocks, or what the engine refused.
         */
        [[nodiscard]] SUSHIRUNTIME_API Result<void> submit_batch(std::vector<BatchStep>& batch,
                                                                 BatchRunState& state);

        /**
         * @brief Returns whether finish_batch() would return without a wait; any thread may ask.
         * @pre submit_batch() returned success for @p state, and finish_batch() has not returned.
         */
        [[nodiscard]] SUSHIRUNTIME_API bool batch_finished(const BatchRunState& state);

        /**
         * @brief Waits for a started batch, advances each graph's States and fills the report.
         * @param state What submit_batch() wrote.
         * @param report The report to fill; the caller has reset it.
         * @return Nothing, or the first failure of the batch; no State advances then.
         */
        [[nodiscard]] SUSHIRUNTIME_API Result<void> finish_batch(std::vector<BatchStep>& batch,
                                                                 const BatchRunState& state,
                                                                 RunReport& report);

        /** @brief Waits for the step submitted on a runtime and returns how it ended. */
        [[nodiscard]] SUSHIRUNTIME_API Result<void> complete_step(const ContextHandle& context);

        /** @brief Returns whether waiting for the submitted step would return at once. */
        [[nodiscard]] SUSHIRUNTIME_API bool step_finished(const ContextHandle& context);

        /** @brief Returns whether a runtime's engine starts a run without blocking. */
        [[nodiscard]] SUSHIRUNTIME_API bool supports_asynchronous_run(const ContextHandle& context);

        /** @brief Returns whether a run is in flight on a runtime. */
        [[nodiscard]] SUSHIRUNTIME_API bool run_in_progress(const ContextHandle& context) noexcept;

        /**
         * @brief Returns the clock a runtime times its runs against.
         * @return A reference valid while the runtime's context is alive.
         */
        [[nodiscard]] SUSHIRUNTIME_API const Clock& run_clock(const ContextHandle& context) noexcept;

        /** @brief Asks the run in flight on a runtime to stop. */
        SUSHIRUNTIME_API void cancel_run(const ContextHandle& context) noexcept;
    } // namespace Detail
} // namespace SushiRuntime
