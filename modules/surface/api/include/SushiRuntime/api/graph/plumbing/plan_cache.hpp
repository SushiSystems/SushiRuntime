/**************************************************************************/
/* plan_cache.hpp                                                         */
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
 * @file plan_cache.hpp
 * @brief Declares PlanCache, the compiled plan of one recorder.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <vector>

#include <SushiRuntime/api/detail/graph_id.hpp>
#include <SushiRuntime/api/detail/node_description.hpp>
#include <SushiRuntime/api/detail/plan.hpp>
#include <SushiRuntime/api/graph/plan_view.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/context/context_handle.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/report/partition_report.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution { class RuntimeContext; }
    namespace Internal::Graph { class TaskGraph; }

    namespace Detail
    {
        struct PlanCacheState;
        class GraphPartition;

        /**
         * @brief Keeps the plan compiled from one recorder and tells when it must be rebuilt.
         *
         * A move leaves the source with no plan and a compile count of zero.
         * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
         */
        class PlanCache
        {
            public:
                /**
                 * @brief Returns how many times the plan has been built.
                 * @return The count since this cache was created or last moved from.
                 */
                [[nodiscard]] std::size_t compile_count() const noexcept { return compiles_; }

                /**
                 * @brief Returns how many builds kept the plan for a recording of equal shape and
                 *        gave its nodes the new work instead of compiling.
                 * @return The count since this cache was created or last moved from.
                 * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
                 */
                [[nodiscard]] std::size_t reuse_count() const noexcept { return reuses_; }

                /**
                 * @brief Returns how many builds ran the coherence planner.
                 *
                 * A build plans copies only when the runtime has two devices or more. A plan whose
                 * copy plan is steady runs again with no planner call; one that is not is stale.
                 * @return The count since this cache was created or last moved from.
                 */
                [[nodiscard]] std::size_t coherence_plan_count() const noexcept { return coherence_plans_; }

                /**
                 * @brief Returns the process-wide id of this graph, never 0 for a graph in use.
                 * @return 0 after a move from this cache.
                 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
                 */
                [[nodiscard]] std::uint64_t id() const noexcept { return id_.value(); }

            protected:
                /**
                 * @brief Names the graph for the profiler; the next build copies the label into the plan's node table.
                 *
                 * Changing it forces no rebuild.
                 */
                void set_label(std::string label) { label_ = std::move(label); }

                /** @brief Starts with no plan built. */
                SUSHIRUNTIME_API PlanCache() noexcept;

                /**
                 * @brief Takes over another cache's plan.
                 * @param other Left with no plan, stale, and a compile count of zero.
                 */
                SUSHIRUNTIME_API PlanCache(PlanCache&& other) noexcept;

                /**
                 * @brief Replaces this cache's plan with another's.
                 * @param other Left with no plan, stale, and a compile count of zero.
                 */
                SUSHIRUNTIME_API PlanCache& operator=(PlanCache&& other) noexcept;

                PlanCache(const PlanCache&) = delete;
                PlanCache& operator=(const PlanCache&) = delete;

                /** @brief Frees the plan. */
                SUSHIRUNTIME_API ~PlanCache();

                /**
                 * @brief Frees everything the plan's task bodies captured and forgets the registration
                 *        of every rule; the plan stays, stale, for a recording of equal shape.
                 * @pre No step that runs the plan is pending.
                 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
                 */
                SUSHIRUNTIME_API void discard() noexcept;

                /**
                 * @brief Returns whether the plan is missing or older than what recorder holds,
                 *        than the context's placement record or than its device timing request,
                 *        holds a copy plan that is not steady, or was placed by a partition a
                 *        horizon has since rebalanced.
                 * @param context The runtime whose rule set the plan was compiled under.
                 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
                 */
                [[nodiscard]] SUSHIRUNTIME_API bool
                stale(const Recorder& recorder, const ContextHandle& context) const noexcept;

                /**
                 * @brief Keeps the plan for a recording of the shape it was built from, or replays
                 *        the recorder onto the restarted backing graph, placing its nodes by the
                 *        context's placement record and machine facts, and keeps the plan.
                 * @return Nothing, the compile's error, or the refusal of a Fail rule whose
                 *         target is absent while no offload coordinator is installed.
                 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
                 */
                [[nodiscard]] SUSHIRUNTIME_API Result<void> build(const Recorder& recorder,
                                                                  const ContextHandle& context);

                /**
                 * @brief Restores the cached plan's per-run state so it can run again.
                 * @pre A plan is built.
                 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
                 */
                SUSHIRUNTIME_API void rearm() noexcept;

                /**
                 * @brief Returns the registration index a rule took at the last build.
                 * @param rule Position in recording order, one per rule.
                 * @return The index, or Detail::K_NO_REGISTRATION for a rule no build has seen.
                 */
                [[nodiscard]] std::uint32_t registration_of(std::size_t rule) const noexcept
                {
                    return !released_ && rule < registrations_.size()
                        ? registrations_[rule] : Detail::K_NO_REGISTRATION;
                }

                /**
                 * @brief Copies what the cached plan orders, one entry per recorded node.
                 * @pre stale() is false for the recorder and context the plan was built from.
                 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
                 */
                [[nodiscard]] SUSHIRUNTIME_API PlanView describe_plan() const;

                /**
                 * @brief Returns the compiled plan; the owning graph and its test seams read it.
                 * @pre A plan is built.
                 */
                [[nodiscard]] SUSHIRUNTIME_API Plan* compiled_plan() noexcept;

                /**
                 * @brief Returns the compiled plan, read-only.
                 * @pre A plan is built.
                 */
                [[nodiscard]] SUSHIRUNTIME_API const Plan* compiled_plan() const noexcept;

                /**
                 * @brief Returns the partition report of this graph's plan in force, with what its runs measured.
                 *
                 * Each graph partitions in its own session, so the report holds this graph's plan and runs
                 * only. It is empty before a partition: one device, no profile file, or nothing planned yet.
                 * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
                 */
                [[nodiscard]] SUSHIRUNTIME_API PartitionReport partition_report() const;

                /** @brief Returns the partition that places this graph and owns its partition session; null before the first build. */
                [[nodiscard]] const GraphPartition* graph_partition() const noexcept
                {
                    return partition_.get();
                }

            private:
                /** @brief Names why the next build() happens, for its log line; a string literal. */
                [[nodiscard]] const char* rebuild_reason(const Recorder& recorder,
                                                         Internal::Execution::RuntimeContext& runtime) const noexcept;

                /**
                 * @brief Keeps the plan when recorder holds a recording of the shape it was built
                 *        from, giving each node the new work.
                 * @return True when the plan was kept; false when a build is needed.
                 * @see docs/design/LAYERED_EXECUTION/PLAN_REUSE.md
                 */
                bool reuse(const Recorder& recorder, Internal::Execution::RuntimeContext& runtime);

                /**
                 * @brief Moves other's plan and counters here and leaves other with none.
                 *
                 * Each cache keeps its own backing graph, so neither allocates one again.
                 * @param other Cache to empty; its profiling request is copied, not cleared.
                 */
                void take(PlanCache& other) noexcept;

                /** @brief The plan and the nodes it names; null until the first build. */
                std::unique_ptr<Detail::PlanCacheState> state_;

                /** @brief Partitions the graph at each build and keeps its answer across builds; null until the first. */
                std::unique_ptr<Detail::GraphPartition> partition_;

                /** @brief Registration index of each rule, as the last build stamped it. */
                std::vector<std::uint32_t> registrations_;

                /** @brief Recorder generation the plan was built at. */
                std::uint64_t built_generation_ = 0;

                /** @brief Counts how many times the backing graph has been compiled. */
                std::size_t compiles_ = 0;

                /** @brief Counts the builds that kept the plan for a recording of equal shape. */
                std::size_t reuses_ = 0;

                /** @brief The graph every build replays onto, restarted first; null until the first build. */
                std::unique_ptr<Internal::Graph::TaskGraph> backing_graph_;

                /** @brief Counts the builds that ran the coherence planner. */
                std::size_t coherence_plans_ = 0;

                /** @brief Set until the first build, and after a discard. */
                bool dirty_ = true;

                /** @brief Set by discard(): the nodes hold no work and registrations are hidden until reuse. */
                bool released_ = false;

                /** @brief The graph's label; a build copies it into the plan. */
                std::string label_;

                /** @brief The identity of this graph; a build copies it into the plan. */
                Detail::GraphId id_;
        };
    } // namespace Detail
} // namespace SushiRuntime
