/**************************************************************************/
/* worker_executor_source.cpp                                             */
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
 * @file worker_executor_source.cpp
 * @brief Defines WorkerExecutorSource, which lists each device of each live worker as an executor of a plan.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/offload_coordination/worker_executor_source.hpp>

#include <memory>
#include <utility>

#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>
#include <SushiRuntime/offload_coordination/device_profile_wire.hpp>
#include <SushiRuntime/partitioning/executor_link.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the link that reaches a worker: half its round trip, then its measured bandwidth. */
            [[nodiscard]] std::shared_ptr<const Internal::Coherence::ExecutorLink> link_of(const WorkerDeviceEntry& entry)
            {
                const double latency_seconds = static_cast<double>(entry.rtt_micros) * 0.5e-6;
                const double bytes_per_second =
                    entry.bytes_per_second > 0.0 ? entry.bytes_per_second : K_UNMEASURED_LINK_BYTES_PER_SECOND;
                return std::make_shared<const Internal::Coherence::MeasuredLink>(latency_seconds, bytes_per_second);
            }
        } // namespace

        WorkerExecutorSource::WorkerExecutorSource(const WorkerDirectory& directory,
                                                   const SharedBuffers& buffers) noexcept
            : directory_(&directory), buffers_(&buffers)
        {

        }

        std::vector<Internal::Coherence::PartitionDevice> WorkerExecutorSource::linked_executors() const
        {
            std::vector<WorkerDeviceEntry> entries;
            directory_->list_devices(entries);
            std::vector<Internal::Coherence::PartitionDevice> devices;
            devices.reserve(entries.size());
            for (const WorkerDeviceEntry& entry : entries)
            {
                Internal::Coherence::PartitionDevice device;
                device.executor = PlannedExecutor(WorkerDevice{entry.worker.value, entry.facts.key});
                device.pool = K_WORKER_POOL_BASE + 256U * entry.worker.value + static_cast<std::uint32_t>(entry.device_index);
                device.link = link_of(entry);
                device.profile = std::make_shared<const Internal::Coherence::DeviceProfile>(profile_of(entry.facts, entry.profile));
                devices.push_back(std::move(device));
            }
            return devices;
        }

        bool WorkerExecutorSource::knows(GlobalHandle buffer) const
        {
            return buffers_->lookup(buffer).has_value();
        }

        std::uint64_t WorkerExecutorSource::generation() const noexcept
        {
            return directory_->device_generation();
        }
    } // namespace Distributed
} // namespace SushiRuntime
