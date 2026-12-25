/**************************************************************************/
/* list_scheduling_partitioner.cpp                                        */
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
 * @file list_scheduling_partitioner.cpp
 * @brief Implements ListSchedulingPartitioner.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/list_scheduling_partitioner.hpp>

#include <algorithm>
#include <cstdint>
#include <initializer_list>
#include <limits>
#include <numeric>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/machine/part_cost.hpp>
#include <SushiRuntime/partitioning/fill_plan.hpp>
#include <SushiRuntime/partitioning/list_schedule.hpp>
#include <SushiRuntime/partitioning/partition_model.hpp>
#include <SushiRuntime/partitioning/planned_homes.hpp>
#include <SushiRuntime/partitioning/split_expansion.hpp>
#include <SushiRuntime/partitioning/split_objective.hpp>
#include <SushiRuntime/partitioning/split_sizing.hpp>
#include <SushiRuntime/partitioning/static_part_times.hpp>
#include <SushiRuntime/partitioning/time_objective.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief Returns the refusal of a job that fits in no plan, with the bytes it puts in each pool. */
            [[nodiscard]] PartitionRefusal capacity_refusal(const PartitionModel& model)
            {
                std::size_t widest = 0;
                std::uint64_t widest_bytes = 0;
                PoolOccupancy empty = model.empty_occupancy();
                for (std::size_t node = 0; node < model.node_count(); ++node)
                {
                    std::uint64_t smallest = std::numeric_limits<std::uint64_t>::max();
                    bool fits_somewhere = false;
                    for (std::size_t pool = 0; pool < model.pool_count(); ++pool)
                    {
                        const std::uint64_t bytes = empty.used(pool) + empty.added_bytes(node, pool);
                        smallest = std::min(smallest, bytes);
                        fits_somewhere = fits_somewhere || bytes <= model.usable_bytes(pool);
                    }
                    if (!fits_somewhere && !model.fixed_device(node) && smallest > widest_bytes)
                    {
                        widest = node;
                        widest_bytes = smallest;
                    }
                }

                if (widest_bytes != 0)
                {
                    PartitionRefusal refusal{Error{ErrorCode::AllocationFailed,
                                                   "node " + std::to_string(widest) +
                                                       " needs more bytes than any pool holds"},
                                             {}};
                    refusal.pools = model.pool_demand(std::vector<std::size_t>{});
                    for (std::size_t pool = 0; pool < model.pool_count(); ++pool)
                        refusal.pools[pool].required = empty.used(pool) + empty.added_bytes(widest, pool);
                    return refusal;
                }

                std::vector<std::size_t> all(model.device_count());
                std::iota(all.begin(), all.end(), std::size_t{0});
                return PartitionRefusal{Error{ErrorCode::AllocationFailed, "the job needs more bytes than the pools hold"},
                                        model.pool_demand(fill_plan(model, all).placement)};
            }

            /** @brief Holds a scheduled plan and whether the floor supplied it. */
            struct Schedule
            {
                ScheduledPlan plan;       /**< Placement, run order and modelled step. */
                bool floor_taken = false; /**< Whether the floor replaced the scheduled plan. */
            };

            /**
             * @brief Returns the scheduled plan of model, or its floor when the floor is faster.
             * @return Nothing when no plan fits.
             */
            [[nodiscard]] std::optional<Schedule> schedule(const PartitionModel& model)
            {
                std::optional<ScheduledPlan> scheduled = list_schedule(model);
                const std::optional<FloorPlan> floor = floor_plan(model);
                if (scheduled && (!floor || !(floor->step_time < scheduled->step_time)))
                    return Schedule{std::move(*scheduled), false};
                if (!floor)
                    return std::nullopt;
                ScheduledPlan taken{floor->placement, std::vector<std::size_t>(model.node_count()), floor->step_time};
                std::iota(taken.order.begin(), taken.order.end(), std::size_t{0});
                return Schedule{std::move(taken), true};
            }

            /**
             * @brief Returns where a split node whose every part runs beyond a link joins them: the device of the
             *        home of the first buffer its first part writes, or the first device that takes whole nodes.
             */
            [[nodiscard]] std::size_t join_device(const PartitionModel& model, const Schedule& chosen, std::size_t row)
            {
                const std::map<GlobalHandle, std::size_t> homes = planned_home_nodes(model.problem());
                for (const std::size_t buffer : model.problem().nodes[row].writes)
                {
                    const auto home = homes.find(model.problem().buffers[buffer].handle);
                    if (home != homes.end() && model.takes_whole_nodes(chosen.plan.placement[home->second]))
                        return chosen.plan.placement[home->second];
                }
                return model.whole_node_devices().front();
            }

            /**
             * @brief Returns the assignment of the original nodes from a schedule of model.
             * @param origin Original node of each node of model, in order.
             */
            [[nodiscard]] PartitionAssignment assignment_of(const PartitionModel& model, const Schedule& chosen,
                                                            const std::vector<std::size_t>& origin)
            {
                PartitionAssignment assignment;
                assignment.floor_taken = chosen.floor_taken;
                assignment.step_time = chosen.plan.step_time;
                assignment.homes = planned_homes(model, chosen.plan.placement);
                const std::size_t originals = origin.empty() ? 0 : origin.back() + 1;
                std::vector<std::optional<std::size_t>> joined(originals);
                std::vector<std::size_t> first_row(originals, 0);
                for (std::size_t node = origin.size(); node-- > 0;)
                    first_row[origin[node]] = node;
                // A node runs, or a split node joins its parts, on its first row that takes whole nodes.
                for (std::size_t node = 0; node < chosen.plan.placement.size(); ++node)
                {
                    const std::size_t device = chosen.plan.placement[node];
                    if (!joined[origin[node]] && model.takes_whole_nodes(device))
                        joined[origin[node]] = device;
                }
                for (std::size_t node = 0; node < originals; ++node)
                    assignment.node_devices.push_back(model.executor(joined[node] ? *joined[node]
                                                                                  : join_device(model, chosen, first_row[node])));
                return assignment;
            }

            /** @brief Returns whether node needs more bytes than any pool holds. */
            [[nodiscard]] bool fits_no_pool(const PartitionModel& model, std::size_t node)
            {
                const PoolOccupancy empty = model.empty_occupancy();
                for (std::size_t pool = 0; pool < model.pool_count(); ++pool)
                {
                    if (empty.used(pool) + empty.added_bytes(node, pool) <= model.usable_bytes(pool))
                        return false;
                }
                return true;
            }

            /** @brief Returns the executor of every device of model, in device order. */
            [[nodiscard]] std::vector<PlannedExecutor> executors_of(const PartitionModel& model)
            {
                std::vector<PlannedExecutor> executors;
                executors.reserve(model.device_count());
                for (std::size_t device = 0; device < model.device_count(); ++device)
                    executors.push_back(model.executor(device));
                return executors;
            }

            /** @brief Returns the bytes the operand maps of split give [0, units) of its axis. */
            [[nodiscard]] std::uint64_t mapped_bytes(const PartitionSplit& split, std::uint64_t units)
            {
                const SplitPart part{split.axis, 0, units, 0, 1};
                std::uint64_t bytes = 0;
                for (const std::vector<PartitionOperand>* operands : {&split.reads, &split.writes})
                {
                    for (const PartitionOperand& operand : *operands)
                        bytes += operand.map.region_of(part).bytes();
                }
                return bytes;
            }

            /**
             * @brief Returns the cost a part of node is sized by: the split's PartCost where it states a term.
             *
             * Unstated operations are the node's operations spread evenly over the axis, rounded up. Unstated
             * bytes are the affine term through the operand maps' bytes of the first unit and of the whole axis.
             * @pre The node declares a split of extent two or more.
             */
            [[nodiscard]] PartCost sizing_cost(const PartitionNode& entry)
            {
                const PartitionSplit& split = *entry.split;
                PartCost cost = split.cost;
                if (cost.operations.is_zero())
                    cost.operations.linear = (entry.cost.operations + split.extent - 1) / split.extent;
                if (cost.bytes.is_zero())
                {
                    const std::uint64_t first = mapped_bytes(split, 1);
                    const std::uint64_t whole = mapped_bytes(split, split.extent);
                    cost.bytes.linear = whole > first ? (whole - first) / (split.extent - 1) : 0;
                    cost.bytes.fixed = first - std::min(first, cost.bytes.linear);
                }
                return cost;
            }

            /**
             * @brief Returns what size_split() knows of each executor of model for the parts of entry.
             * @pre entry declares a split; when that split is local, an executor behind a link cannot run a part.
             */
            [[nodiscard]] std::vector<SplitExecutor> split_executors(const PartitionModel& model,
                                                                     const PartTimeSource& times,
                                                                     const PartitionNode& entry)
            {
                const OperationKind kind = entry.cost.kind;
                std::vector<SplitExecutor> executors;
                executors.reserve(model.device_count());
                for (std::size_t device = 0; device < model.device_count(); ++device)
                {
                    if (entry.split->is_local && model.link(device) != nullptr)
                    {
                        executors.push_back(SplitExecutor{});
                        continue;
                    }
                    const PlannedExecutor& executor = model.executor(device);
                    // A source that cannot price the executor leaves it the constant rate of the profile that prices it.
                    SpeedCurve curve = times.curve(executor, kind);
                    if (curve.is_empty())
                        curve = static_curve(model.profile(device), kind);
                    executors.push_back(SplitExecutor{std::move(curve), times.launch_seconds(executor), model.link(device)});
                }
                return executors;
            }

            /** @brief Returns the parts node is cut into, or nothing when it declares no split it may take. */
            [[nodiscard]] std::vector<SizedPart> declared_parts(const PartitionModel& model, const PartTimeSource& times,
                                                                std::size_t node)
            {
                const PartitionNode& entry = model.problem().nodes[node];
                if (!entry.split || entry.split->writes.empty() || entry.split->extent < 2 || entry.consumer_placed)
                    return {};
                std::vector<SizedPart> parts =
                    size_split(entry.split->axis, entry.split->extent, entry.split->grain, sizing_cost(entry),
                               split_executors(model, times, entry));
                if (parts.size() < 2)
                    return {};
                return parts;
            }

            /** @brief Holds a plan of the problem and what it costs: its step and the busy time of each executor. */
            struct Candidate
            {
                PartitionAssignment assignment; /**< The plan. */
                SplitOutcome outcome;           /**< Its step and the busy time and power of each executor. */
            };

            /** @brief Returns the busy time of each executor of model under a schedule, with the power its profile states. */
            [[nodiscard]] SplitOutcome outcome_of(const PartitionModel& model,
                                                  const Schedule& chosen)
            {
                SplitOutcome outcome;
                outcome.step_seconds = chosen.plan.step_time;
                outcome.busy.resize(model.device_count());
                for (std::size_t device = 0; device < model.device_count(); ++device)
                {
                    outcome.busy[device].power_watts = model.profile(device).power_watts;
                }
                for (std::size_t node = 0; node < chosen.plan.placement.size(); ++node)
                {
                    const std::size_t device = chosen.plan.placement[node];
                    outcome.busy[device].seconds += model.node_time(node, device);
                }
                return outcome;
            }

            /**
             * @brief Returns the plan of the problem with each node that has parts cut into them.
             * @return Nothing when that problem fits in no plan.
             */
            [[nodiscard]] std::optional<Candidate> split_candidate(
                const PartitionProblem& problem, const CostModel& costs,
                const std::vector<std::vector<SizedPart>>& parts, const std::vector<PlannedExecutor>& devices)
            {
                const SplitExpansion expansion = expand_splits(problem, parts, devices);
                Result<PartitionModel, PartitionRefusal> built = PartitionModel::build(expansion.problem, costs);
                if (!built)
                    return std::nullopt;
                const std::optional<Schedule> chosen = schedule(built.value());
                if (!chosen)
                    return std::nullopt;
                Candidate candidate{assignment_of(built.value(), *chosen, expansion.origin),
                                    outcome_of(built.value(), *chosen)};
                candidate.assignment.splits = planned_splits(problem, parts, devices);
                return candidate;
            }
        } // namespace

        ListSchedulingPartitioner::ListSchedulingPartitioner(std::shared_ptr<const CostModel> costs,
                                                             std::shared_ptr<const PartTimeSource> times,
                                                             std::shared_ptr<const SplitObjective> objective)
            : costs_(std::move(costs)), times_(std::move(times)), objective_(std::move(objective))
        {
            SR_VERIFY(costs_ != nullptr, "ListSchedulingPartitioner: pass a cost model, not null.");
            SR_VERIFY(times_ != nullptr, "ListSchedulingPartitioner: pass a part time source, not null.");
        }

        ListSchedulingPartitioner::ListSchedulingPartitioner(std::shared_ptr<const CostModel> costs)
            : ListSchedulingPartitioner(costs, std::make_shared<const StaticPartTimes>(costs),
                                        std::make_shared<const TimeObjective>())
        {

        }

        Result<PartitionAssignment, PartitionRefusal> ListSchedulingPartitioner::partition(
            const PartitionProblem& problem) const
        {
            Result<PartitionModel, PartitionRefusal> built = PartitionModel::build(problem, *costs_);
            if (!built)
                return make_error(std::move(built.error()));
            const PartitionModel& model = built.value();

            std::vector<std::size_t> origin(model.node_count());
            std::iota(origin.begin(), origin.end(), std::size_t{0});
            std::optional<Candidate> best;
            if (const std::optional<Schedule> whole = schedule(model))
                best = Candidate{assignment_of(model, *whole, origin), outcome_of(model, *whole)};

            if (objective_ != nullptr)
            {
                const std::vector<PlannedExecutor> devices = executors_of(model);
                std::vector<std::vector<SizedPart>> taken(model.node_count());
                std::vector<std::size_t> optional_nodes;
                bool forced = false;
                for (std::size_t node = 0; node < model.node_count(); ++node)
                {
                    std::vector<SizedPart> parts = declared_parts(model, *times_, node);
                    if (parts.empty())
                        continue;
                    if (fits_no_pool(model, node))
                    {
                        taken[node] = std::move(parts);
                        forced = true;
                    }
                    else
                    {
                        optional_nodes.push_back(node);
                    }
                }
                if (forced)
                {
                    std::optional<Candidate> cut = split_candidate(problem, *costs_, taken, devices);
                    if (cut && (!best || objective_->is_accepted(best->outcome, cut->outcome)))
                        best = std::move(cut);
                }
                for (const std::size_t node : optional_nodes)
                {
                    std::vector<std::vector<SizedPart>> trial = taken;
                    trial[node] = declared_parts(model, *times_, node);
                    std::optional<Candidate> cut = split_candidate(problem, *costs_, trial, devices);
                    if (cut && (!best || objective_->is_accepted(best->outcome, cut->outcome)))
                    {
                        best = std::move(cut);
                        taken = std::move(trial);
                    }
                }
            }

            if (!best)
                return make_error(capacity_refusal(model));
            return std::move(best->assignment);
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
