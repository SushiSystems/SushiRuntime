/**************************************************************************/
/* advanced_controls.cpp                                                  */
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
 * @file advanced_controls.cpp
 * @brief Implements AdvancedControls, the view of a runtime's devices and counters.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/runtime/README.md
 */

#include <SushiRuntime/api/runtime/advanced_controls.hpp>

#include <cstddef>
#include <filesystem>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/execution/runtime_settings.hpp>
#include <SushiRuntime/machine/device_description.hpp>
#include <SushiRuntime/machine/worker_pool.hpp>
#include <SushiRuntime/memory/usm_allocator.hpp>
#include <SushiRuntime/observability/transfer_counters.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/partition_session/placement_journal.hpp>
#include <SushiRuntime/task/offload_coordinator.hpp>
#include <SushiRuntime/machine/part_kernels.hpp>
#include <SushiRuntime/report/transfer_observer.hpp>

namespace SushiRuntime
{
    std::size_t AdvancedControls::device_count() const
    {
        return Internal::ContextAccess::context(context_).devices().count();
    }

    const std::vector<DeviceDescription>& AdvancedControls::devices() const
    {
        return Internal::ContextAccess::context(context_).devices().devices();
    }

    sycl::queue& AdvancedControls::queue(DeviceIndex device) const
    {
        return Internal::ContextAccess::context(context_).devices().queue(device.value());
    }

    std::optional<DeviceIndex> AdvancedControls::device_of(const sycl::queue& queue) const
    {
        const std::optional<std::size_t> device =
            Internal::ContextAccess::context(context_).devices().device_of(queue);
        if (!device)
            return std::nullopt;
        return DeviceIndex{*device};
    }

    bool AdvancedControls::is_rebalancer_enabled() const
    {
        return Internal::ContextAccess::context(context_).execution_engine().rebalancer_enabled();
    }

    WorkerPool AdvancedControls::worker_pool() const
    {
        return Internal::ContextAccess::context(context_).execution_engine().worker_pool();
    }

    std::size_t AdvancedControls::live_allocation_count() const
    {
        return Internal::ContextAccess::context(context_).handle_ports().registry.live_count();
    }

    std::size_t AdvancedControls::host_to_device_bytes() const noexcept
    {
        return Internal::ContextAccess::context(context_).transfers().host_to_device();
    }

    std::size_t AdvancedControls::device_to_host_bytes() const noexcept
    {
        return Internal::ContextAccess::context(context_).transfers().device_to_host();
    }

    void AdvancedControls::install_offload(std::shared_ptr<Internal::Graph::OffloadCoordinator> coordinator) const
    {
        Internal::ContextAccess::context(context_).install_offload(std::move(coordinator));
    }

    void AdvancedControls::install_part_kernels(std::shared_ptr<const PartKernels> kernels) const
    {
        Internal::ContextAccess::context(context_).install_part_kernels(std::move(kernels));
    }

    void AdvancedControls::install_transfer_observer(
        std::shared_ptr<SushiRuntime::TransferObserver> observer) const
    {
        Internal::ContextAccess::context(context_).install_transfer_observer(std::move(observer));
    }

    Result<void> AdvancedControls::replay_placements(const std::string& journal_file) const
    {
        Result<std::vector<Internal::Coherence::PlacementJournalEntry>> entries =
            Internal::Coherence::PlacementJournal::read(std::filesystem::path(journal_file));
        if (!entries)
            return make_error(std::move(entries.error()));
        return Internal::ContextAccess::context(context_).partitioning().replay(std::move(entries.value()));
    }
} // namespace SushiRuntime
