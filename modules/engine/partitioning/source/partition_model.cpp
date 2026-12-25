/**************************************************************************/
/* partition_model.cpp                                                    */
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
 * @file partition_model.cpp
 * @brief Implements PartitionModel.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/partition_model.hpp>

#include <algorithm>
#include <initializer_list>
#include <limits>
#include <map>
#include <numeric>
#include <string>
#include <utility>

#include <SushiRuntime/partitioning/planned_homes.hpp>
#include <SushiRuntime/partitioning/step_simulation.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief Returns a refusal of class code that carries no pool rows. */
            [[nodiscard]] PartitionRefusal refusal(ErrorCode code, std::string message)
            {
                return PartitionRefusal{Error{code, std::move(message)}, {}};
            }

            /** @brief Returns the index of key among devices, or nothing. */
            [[nodiscard]] std::optional<std::size_t> index_of(const std::vector<PlannedExecutor>& devices,
                                                              const PlannedExecutor& key)
            {
                const auto found = std::lower_bound(devices.begin(), devices.end(), key);
                if (found == devices.end() || *found != key)
                    return std::nullopt;
                return static_cast<std::size_t>(found - devices.begin());
            }
        } // namespace

        Result<PartitionModel, PartitionRefusal> PartitionModel::build(const PartitionProblem& problem,
                                                                       const CostModel& costs)
        {
            PartitionModel model(problem, costs);

            std::map<PlannedExecutor, const PartitionDevice*> listed;
            for (const PartitionDevice& device : problem.devices)
                listed.emplace(device.executor, &device);

            std::map<std::uint32_t, std::size_t> pool_index;
            for (const auto& entry : listed)
            {
                // The cost model holds this machine's profiles; a worker's device is priced by the one it reported.
                const LocalDevice* local = entry.first.local();
                const DeviceProfile* profile =
                    entry.second->profile != nullptr ? entry.second->profile.get()
                                                     : (local != nullptr ? costs.profile(local->device) : nullptr);
                if (profile == nullptr)
                    continue;
                if (entry.second->link == nullptr)
                    model.whole_node_devices_.push_back(model.devices_.size());
                model.devices_.push_back(entry.first);
                model.profiles_.push_back(profile);
                model.copy_paths_.push_back(entry.second->copy_path);
                model.links_.push_back(entry.second->link);
                const std::uint64_t usable = profile->capacity_bytes -
                                           std::min(profile->reserve_bytes, profile->capacity_bytes);
                const auto inserted = pool_index.emplace(entry.second->pool, model.pool_ids_.size());
                if (inserted.second)
                {
                    model.pool_ids_.push_back(entry.second->pool);
                    model.usable_.push_back(usable);
                }
                else
                {
                    // Every member reaches the one memory, so the pool holds what its widest member reports.
                    std::uint64_t& held = model.usable_[inserted.first->second];
                    held = std::max(held, usable);
                }
                model.device_pool_.push_back(inserted.first->second);
            }
            if (model.devices_.size() > K_MAX_DEVICES)
                return make_error(refusal(ErrorCode::Unsupported, "the partitioner takes at most sixteen profiled devices"));
            if (!problem.nodes.empty() && model.devices_.empty())
                return make_error(refusal(ErrorCode::InvalidState, "no device has a profile; measure one first"));

            const auto resolve = [&](const PlannedExecutor& key) -> Result<std::size_t, PartitionRefusal>
            {
                if (listed.find(key) == listed.end())
                    return make_error(refusal(ErrorCode::InvalidArgument, "a node or buffer names a device the problem does not list"));
                const std::optional<std::size_t> index = index_of(model.devices_, key);
                if (!index)
                    return make_error(refusal(ErrorCode::InvalidState, "a node or buffer is on a device with no profile; measure it first"));
                return *index;
            };

            model.buffer_pool_.assign(problem.buffers.size(), std::nullopt);
            std::vector<std::optional<std::size_t>> buffer_device(problem.buffers.size());
            for (std::size_t buffer = 0; buffer < problem.buffers.size(); ++buffer)
            {
                if (!problem.buffers[buffer].device)
                    continue;
                Result<std::size_t, PartitionRefusal> device = resolve(*problem.buffers[buffer].device);
                if (!device)
                    return make_error(device.error());
                if (!model.takes_whole_nodes(device.value()))
                    return make_error(refusal(ErrorCode::InvalidArgument, "a buffer is stated on an executor reached through a link"));
                buffer_device[buffer] = device.value();
                model.buffer_pool_[buffer] = model.device_pool_[device.value()];
            }

            model.fixed_.assign(problem.nodes.size(), std::nullopt);
            for (std::size_t node = 0; node < problem.nodes.size(); ++node)
            {
                const PartitionNode& entry = problem.nodes[node];
                std::optional<std::size_t> fixed;
                if (entry.placed)
                {
                    Result<std::size_t, PartitionRefusal> device = resolve(*entry.placed);
                    if (!device)
                        return make_error(device.error());
                    fixed = device.value();
                }
                for (const std::vector<std::size_t>* list : {&entry.reads, &entry.writes})
                {
                    for (const std::size_t buffer : *list)
                    {
                        if (buffer >= problem.buffers.size())
                            return make_error(refusal(ErrorCode::InvalidArgument, "a node names a buffer index out of range"));
                    }
                }
                for (const std::size_t buffer : entry.writes)
                {
                    if (!buffer_device[buffer])
                        continue;
                    if (fixed && *fixed != *buffer_device[buffer])
                        return make_error(refusal(ErrorCode::InvalidArgument, "a node is fixed to two devices"));
                    fixed = buffer_device[buffer];
                }
                model.fixed_[node] = fixed;
            }

            std::map<GlobalHandle, std::size_t> handles;
            const auto handle_index = [&](const GlobalHandle& handle)
            {
                const auto inserted = handles.emplace(handle, model.handle_device_.size());
                if (inserted.second)
                {
                    model.handle_device_.push_back(std::nullopt);
                    model.home_node_.push_back(std::nullopt);
                }
                return inserted.first->second;
            };
            for (std::size_t buffer = 0; buffer < problem.buffers.size(); ++buffer)
            {
                const std::size_t handle = handle_index(problem.buffers[buffer].handle);
                if (buffer_device[buffer])
                    model.handle_device_[handle] = buffer_device[buffer];
            }
            for (const auto& home : planned_home_nodes(problem))
                model.home_node_[handles.at(home.first)] = home.second;
            const auto resolve_ranges =[&](const std::optional<std::vector<BufferRange>>& stated,
                                            const std::vector<std::size_t>& buffers,
                                            std::vector<Range>& resolved) -> bool
            {
                if (!stated)
                {
                    for (const std::size_t buffer : buffers)
                        resolved.push_back(Range{handle_index(problem.buffers[buffer].handle), 0,
                                                 problem.buffers[buffer].bytes});
                    return true;
                }
                for (const BufferRange& range : *stated)
                {
                    if (range.begin > range.end)
                        return false;
                    resolved.push_back(Range{handle_index(range.handle), range.begin, range.end});
                }
                return true;
            };
            model.node_reads_.assign(problem.nodes.size(), {});
            model.node_writes_.assign(problem.nodes.size(), {});
            for (std::size_t node = 0; node < problem.nodes.size(); ++node)
            {
                const PartitionNode& entry = problem.nodes[node];
                if (!resolve_ranges(entry.read_ranges, entry.reads, model.node_reads_[node]) ||
                    !resolve_ranges(entry.write_ranges, entry.writes, model.node_writes_[node]))
                    return make_error(refusal(ErrorCode::InvalidArgument, "a node names a byte range that ends before it begins"));
            }

            model.edges_into_.assign(problem.nodes.size(), {});
            model.edges_out_of_.assign(problem.nodes.size(), {});
            for (std::size_t edge = 0; edge < problem.edges.size(); ++edge)
            {
                const PartitionEdge& entry = problem.edges[edge];
                if (entry.from >= entry.to || entry.to >= problem.nodes.size())
                    return make_error(refusal(ErrorCode::InvalidArgument, "an edge does not run forward in recording order"));
                model.edges_into_[entry.to].push_back(edge);
                model.edges_out_of_[entry.from].push_back(edge);
            }

            model.node_times_.assign(problem.nodes.size() * model.devices_.size(), 0.0);
            for (std::size_t node = 0; node < problem.nodes.size(); ++node)
            {
                for (std::size_t device = 0; device < model.devices_.size(); ++device)
                {
                    model.node_times_[node * model.devices_.size() + device] =
                        CostModel::node_time_on(*model.profiles_[device], problem.nodes[node].cost);
                }
            }
            return model;
        }

        double PartitionModel::link_time(std::size_t device, std::uint64_t bytes) const
        {
            const std::shared_ptr<const ExecutorLink>& link = links_[device];
            return link != nullptr ? link->transfer_seconds(bytes) : 0.0;
        }

        double PartitionModel::crossing_time(std::size_t source_device, std::size_t target_device,
                                             std::uint64_t bytes) const
        {
            const double links = link_time(source_device, bytes) + link_time(target_device, bytes);
            // A path profile prices a copy between two devices of this machine; a link carries the rest.
            if (links_[source_device] != nullptr || links_[target_device] != nullptr)
                return links;
            const std::optional<double> seconds =
                costs_->transfer_time(devices_[source_device].local()->device, devices_[target_device].local()->device,
                                      copy_paths_[source_device], static_cast<std::size_t>(bytes));
            return seconds.value_or(std::numeric_limits<double>::infinity());
        }

        double PartitionModel::edge_time(std::size_t edge, std::size_t source_device, std::size_t target_device) const
        {
            if (device_pool_[source_device] == device_pool_[target_device])
                return 0.0;
            return crossing_time(source_device, target_device, problem_->edges[edge].bytes);
        }

        double PartitionModel::copy_time(std::size_t source_device, std::size_t target_device,
                                         std::uint64_t bytes) const
        {
            if (device_pool_[source_device] == device_pool_[target_device] || bytes == 0)
                return 0.0;
            return crossing_time(source_device, target_device, bytes);
        }

        double PartitionModel::step_time(const std::vector<std::size_t>& placement,
                                         const std::vector<std::size_t>& order) const
        {
            StepSimulation simulation(*this, placement);
            for (const std::size_t node : order)
                simulation.commit(node, placement[node]);
            return simulation.makespan();
        }

        double PartitionModel::step_time(const std::vector<std::size_t>& placement) const
        {
            std::vector<std::size_t> order(placement.size());
            std::iota(order.begin(), order.end(), std::size_t{0});
            return step_time(placement, order);
        }

        std::vector<PoolShortfall> PartitionModel::pool_demand(const std::vector<std::size_t>& placement) const
        {
            PoolOccupancy occupancy = empty_occupancy();
            for (std::size_t node = 0; node < placement.size(); ++node)
                occupancy.add(node, device_pool_[placement[node]]);
            std::vector<PoolShortfall> demand;
            demand.reserve(pool_ids_.size());
            for (std::size_t pool = 0; pool < pool_ids_.size(); ++pool)
                demand.push_back(PoolShortfall{pool_ids_[pool], occupancy.used(pool), usable_[pool]});
            return demand;
        }

        bool PartitionModel::fits(const std::vector<std::size_t>& placement) const
        {
            for (const PoolShortfall& pool : pool_demand(placement))
            {
                if (pool.missing() != 0)
                    return false;
            }
            return true;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
