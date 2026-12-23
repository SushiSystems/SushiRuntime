/**************************************************************************/
/* plan_cache.cpp                                                         */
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
 * @file plan_cache.cpp
 * @brief Implements PlanCache, which builds and keeps the plan of one recorder.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
 */

#include <SushiRuntime/api/graph/plumbing/plan_cache.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/api/api_log_category.hpp>
#include <SushiRuntime/coherence/copy_plan.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/execution/chain_plan.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/graph/task_graph.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/task/node.hpp>

#include <SushiRuntime/engine_handles/plan_access.hpp>
#include "node_emitters.hpp"
#include "recorder_replay.hpp"
#include "recorder_shape.hpp"
#include "host_write_watch.hpp"
#include "graph_partition.hpp"
#include "region_coherence.hpp"
#include "rule_stamp.hpp"

namespace SushiRuntime
{
    namespace Detail
    {
        /**
         * @brief Holds the compiled plan of a PlanCache and the nodes of it a recorder named.
         * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
         */
        struct PlanCacheState
        {
            /** @brief Names one node of plan and the rule that recorded it. */
            struct RecordedNode
            {
                Internal::Graph::Node* node = nullptr; /**< Owned by plan. */
                std::size_t rule = 0; /**< Position of the rule in recording order. */
            };

            /** @brief The compiled plan. */
            Internal::Graph::CompiledGraph plan;

            /** @brief The nodes of plan in recording order; plan lists them in its own. */
            std::vector<RecordedNode> recorded;

            /** @brief The placement record plan was compiled under; its rules may be null. */
            std::shared_ptr<const Internal::Execution::RuntimeContext::PlacementSnapshot>
                placement;

            /** @brief Copy plan spliced into plan; nothing when the planner did not run. */
            std::optional<Internal::Coherence::CopyPlan> copy_plan;

            /** @brief Says when the host wrote a buffer of copy_plan; nothing when copy_plan is nothing. */
            std::optional<HostWriteWatch> host_writes;

            /** @brief The shape of each recorded node plan was built from, in recording order. */
            std::vector<NodeShape> shapes;

            /** @brief The rule of each recorded node plan was built from. */
            std::vector<std::uint32_t> shape_rules;

            /** @brief The name of each rule plan was built from; none for the default. */
            std::vector<std::optional<std::string>> rule_names;

            /** @brief The region lists a State rule is compared through; their capacity is kept. */
            ShapeScratch shape_scratch;
        };

        PlanCache::PlanCache() noexcept = default;

        PlanCache::PlanCache(PlanCache&& other) noexcept
        {
            take(other);
        }

        PlanCache& PlanCache::operator=(PlanCache&& other) noexcept
        {
            if (this != &other)
                take(other);
            return *this;
        }

        PlanCache::~PlanCache() = default;

        Result<void> PlanCache::build(const Recorder& recorder, const ContextHandle& context)
        {
            using Internal::Graph::TaskGraph;

            Internal::Execution::RuntimeContext& runtime =
                Internal::ContextAccess::context(context);
            SR_ZONE(runtime.profile_collector(), "plan.build");
            const auto build_started = std::chrono::steady_clock::now();
            if (reuse(recorder, runtime))
                return {};
            const char* const reason = rebuild_reason(recorder, runtime);
            auto built = std::make_unique<Detail::PlanCacheState>();
            if (backing_graph_ == nullptr)
                backing_graph_ = std::make_unique<TaskGraph>();
            TaskGraph& backing_graph = *backing_graph_;
            backing_graph.restart();
            std::vector<std::uint32_t> registrations(recorder.rule_count(),
                                                     TaskGraph::K_NO_REGISTRATION);
            built->recorded.reserve(recorder.node_count());
            built->placement = runtime.placement();
            const RuleStamp stamp(built->placement->rules.get(), runtime.machine_facts(),
                                  !built->placement->offload_installed);
            std::optional<Error> refusal;
            Detail::RecorderReplay::replay(
                recorder, backing_graph,
                [&built, &registrations, &backing_graph, &stamp, &refusal](std::size_t rule,
                                                                          std::size_t)
                {
                    Internal::Graph::Node* added = backing_graph.last_node_added();
                    if (added)
                    {
                        Result<void> stamped = stamp.stamp(*added);
                        if (!stamped && !refusal)
                            refusal = std::move(stamped.error());
                        registrations[rule] = added->registration_index;
                        built->recorded.push_back(
                            Detail::PlanCacheState::RecordedNode{added, rule});
                    }
                });
            if (refusal)
                return make_error(std::move(*refusal));
            // The planned copies join the nodes before compile() finds the roots and leaves.
            bool planned = false;
            if (partition_ == nullptr)
                partition_ = std::make_unique<Detail::GraphPartition>();
            Detail::GraphPartition& partition = *partition_;
            const TaskGraph::NodeSplice coherence =
                [&built, &runtime, &planned, &partition](std::vector<sushi_ptr<Internal::Graph::Node>>& nodes)
                -> Result<void>
            {
                // A static graph is one region, so a partition of its nodes is the graph-wide one.
                Result<void> placed;
                {
                    SR_ZONE_FINE(runtime.profile_collector(), "plan.partition");
                    placed = partition.place(nodes, partition.executors(runtime), runtime);
                }
                if (!placed)
                    return placed;
                Result<std::optional<Internal::Coherence::CopyPlan>> coherent =
                    std::optional<Internal::Coherence::CopyPlan>{};
                {
                    SR_ZONE_FINE(runtime.profile_collector(), "plan.coherence");
                    coherent = plan_region_coherence(nodes, runtime);
                }
                if (!coherent)
                    return make_error(std::move(coherent.error()));
                planned = coherent.value().has_value();
                built->copy_plan = std::move(coherent.value());
                if (planned)
                    built->host_writes.emplace(nodes, runtime.handle_ports().host_writes);
                return {};
            };
            // Nothing of this build is kept until it compiled; a failure leaves the last one whole.
            Result<Internal::Graph::CompiledGraph> compiled =
                backing_graph.compile(runtime.profile_collector(), coherence);
            if (!compiled)
                return make_error(std::move(compiled.error()));
            if (planned)
                ++coherence_plans_;
            built->plan = std::move(*compiled);
            {
                SR_ZONE_FINE(runtime.profile_collector(), "plan.prepare");
                runtime.execution_engine().prepare(built->plan, built->placement->rules);
                built->plan.label = label_;
                built->plan.graph_id = id_.value();
                built->plan.capture_base_state();
            }
            {
                SR_ZONE_FINE(runtime.profile_collector(), "plan.classify");
                built->plan.chain = Internal::Execution::classify_chain(built->plan, runtime);
            }
            Detail::RecorderShape::keep_shape(recorder, built->shapes, built->shape_rules,
                                               built->rule_names);
            state_ = std::move(built);
            registrations_ = std::move(registrations);
            dirty_ = false;
            released_ = false;
            built_generation_ = recorder.generation();
            ++compiles_;
            SR_LOG_DEBUG(K_API_LOG_CATEGORY, "Plan built ({}): {} nodes in {} ms.", reason,
                         state_->plan.all_nodes.size(),
                         std::chrono::duration<double, std::milli>(
                             std::chrono::steady_clock::now() - build_started).count());
            return {};
        }

        bool PlanCache::reuse(const Recorder& recorder, Internal::Execution::RuntimeContext& runtime)
        {
            if (state_ == nullptr || dirty_)
                return false;
            if (state_->placement->generation != runtime.placement()->generation)
                return false;
            if (state_->copy_plan && !state_->copy_plan->steady)
                return false;
            if (state_->host_writes && state_->host_writes->written(runtime.handle_ports().host_writes))
                return false;
            if (partition_ != nullptr &&
                (partition_->rebalanced() || partition_->executors_changed(runtime.partitioning())))
                return false;
            if (!Detail::RecorderShape::has_shape(recorder, state_->shapes, state_->shape_rules,
                                                   state_->rule_names, state_->shape_scratch))
                return false;
            SR_ZONE_FINE(runtime.profile_collector(), "plan.reuse");
            Detail::PlanCacheState& kept = *state_;
            Detail::RecorderShape::rebind(recorder, [&kept](std::size_t position) -> Internal::Graph::Node&
            {
                return *kept.recorded[position].node;
            });
            kept.plan.rearm();
            if (runtime.offload() != nullptr)
            {
                {
                    // rebind cleared what prepare() decided; it decides again from the new work.
                    SR_ZONE_FINE(runtime.profile_collector(), "plan.prepare");
                    runtime.execution_engine().prepare(kept.plan, kept.placement->rules);
                }
                {
                    // A new classification drops the recorded step, which holds the old work.
                    SR_ZONE_FINE(runtime.profile_collector(), "plan.classify");
                    kept.plan.chain = Internal::Execution::classify_chain(kept.plan, runtime);
                }
            }
            else
            {
                // The next replayed run compares the rebound captures with the recorded ones.
                kept.plan.chain.replay.mark_rebound();
            }
            released_ = false;
            built_generation_ = recorder.generation();
            ++reuses_;
            SR_LOG_DEBUG(K_API_LOG_CATEGORY, "Plan reused: {} nodes took the work of an equal recording.",
                         kept.recorded.size());
            return true;
        }

        const char* PlanCache::rebuild_reason(const Recorder& recorder,
                                              Internal::Execution::RuntimeContext& runtime) const noexcept
        {
            if (state_ == nullptr)
                return "first build, or the plan was discarded";
            if (built_generation_ != recorder.generation())
                return "the recorder changed";
            if (released_)
                return "the graph was cleared";
            if (state_->placement->generation != runtime.placement()->generation)
                return "the placement changed";
            if (state_->copy_plan && !state_->copy_plan->steady)
                return "the copy plan is not steady";
            if (state_->host_writes && state_->host_writes->written(runtime.handle_ports().host_writes))
                return "the host wrote a buffer of the copy plan";
            if (partition_ != nullptr && partition_->rebalanced())
                return "a horizon rebalanced the partition";
            if (partition_ != nullptr && partition_->executors_changed(runtime.partitioning()))
                return "a worker of the cluster came or went";
            return "the plan was marked for a rebuild";
        }

        bool PlanCache::stale(const Recorder& recorder, const ContextHandle& context) const noexcept
        {
            if (state_ == nullptr || dirty_ || released_ ||
                built_generation_ != recorder.generation())
                return true;
            // A copy plan that is not steady left the directory where it cannot run again.
            if (state_->copy_plan && !state_->copy_plan->steady)
                return true;
            Internal::Execution::RuntimeContext& runtime = Internal::ContextAccess::context(context);
            // A host write between runs left the directory where the stored copy plan does not hold.
            if (state_->host_writes && state_->host_writes->written(runtime.handle_ports().host_writes))
                return true;
            // A horizon put another plan in force, or the executors the graph was placed over are others now.
            if (partition_ != nullptr &&
                (partition_->rebalanced() || partition_->executors_changed(runtime.partitioning())))
                return true;
            return state_->placement->generation != runtime.placement()->generation;
        }

        void PlanCache::rearm() noexcept
        {
            state_->plan.rearm();
        }

        PlanView PlanCache::describe_plan() const
        {
            PlanView view;
            if (state_ == nullptr)
                return view;
            view.nodes.reserve(state_->recorded.size());
            for (const Detail::PlanCacheState::RecordedNode& recorded : state_->recorded)
            {
                const Internal::Graph::Node& node = *recorded.node;
                PlanNode described;
                described.rule = recorded.rule;
                if (node.metadata.name != nullptr)
                    described.name = node.metadata.name;
                if (node.metadata.origin != nullptr)
                    described.origin = node.metadata.origin;
                described.operation = node.metadata.op_id;
                described.placement_class = node.metadata.placement_class;
                described.placement_key = node.metadata.placement_key;
                described.determinism = node.metadata.determinism;
                described.cost = node.metadata.cost;
                described.splittable = node.declared_split != nullptr;
                if (node.metadata.placement_rule)
                    described.placement_rule = *node.metadata.placement_rule;
                described.predecessor_count =
                    static_cast<std::size_t>(state_->plan.base_in_degree[node.plan_index]);
                described.reads = node.io_reads_;
                described.writes = node.io_writes_;
                view.nodes.push_back(std::move(described));
            }
            return view;
        }

        Plan* PlanCache::compiled_plan() noexcept
        {
            return surface_plan(&state_->plan);
        }

        const Plan* PlanCache::compiled_plan() const noexcept
        {
            return surface_plan(&state_->plan);
        }

        PartitionReport PlanCache::partition_report() const
        {
            return partition_ != nullptr ? partition_->report() : PartitionReport{};
        }

        void PlanCache::discard() noexcept
        {
            // The plan stays as a candidate for reuse; nothing a body captured stays with it.
            if (state_ != nullptr)
            {
                for (const Detail::PlanCacheState::RecordedNode& recorded : state_->recorded)
                {
                    release_described_work(*recorded.node);
                    // The recorder's clear() frees the labels these point into.
                    recorded.node->metadata.name = nullptr;
                    recorded.node->metadata.origin = nullptr;
                }
                state_->plan.chain.replay.mark_rebound();
            }
            released_ = true;
        }

        void PlanCache::take(PlanCache& other) noexcept
        {
            state_ = std::move(other.state_);
            partition_ = std::move(other.partition_);
            registrations_ = std::exchange(other.registrations_, {});
            built_generation_ = std::exchange(other.built_generation_, 0);
            compiles_ = std::exchange(other.compiles_, 0);
            reuses_ = std::exchange(other.reuses_, 0);
            coherence_plans_ = std::exchange(other.coherence_plans_, 0);
            dirty_ = std::exchange(other.dirty_, true);
            released_ = std::exchange(other.released_, false);
            label_ = std::exchange(other.label_, {});
            id_ = std::move(other.id_);
        }
    } // namespace Detail
} // namespace SushiRuntime
