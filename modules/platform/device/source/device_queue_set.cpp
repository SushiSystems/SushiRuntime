/**************************************************************************/
/* device_queue_set.cpp                                                   */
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
 * @file device_queue_set.cpp
 * @brief Builds the SYCL queues of every device and routes NUMA nodes to devices.
 * @author Mustafa Garip
 * @see modules/platform/device/README.md
 */

#include <SushiRuntime/device/device_queue_set.hpp>

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <SushiLog/text/value_text.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/device/device_log_category.hpp>
#include <SushiRuntime/device/sycl_queue_factory.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>

namespace SushiRuntime
{
    namespace Internal::Device
    {
        namespace
        {
            /** @brief Marks the in-order half of a device's slots. */
            constexpr std::size_t K_IN_ORDER_OFFSET = 2;

            /** @brief Marks the profiling slot within each half. */
            constexpr std::size_t K_PROFILING_OFFSET = 1;

            /** @brief Returns the offset of a flavour among a device's slots. */
            constexpr std::size_t offset_of(QueueFlavour flavour) noexcept
            {
                return (flavour.in_order ? K_IN_ORDER_OFFSET : 0)
                     + (flavour.profiling ? K_PROFILING_OFFSET : 0);
            }

            /** @brief Returns the flavour a slot offset stands for. */
            constexpr QueueFlavour flavour_of(std::size_t offset) noexcept
            {
                return QueueFlavour{(offset & K_IN_ORDER_OFFSET) != 0,
                                    (offset & K_PROFILING_OFFSET) != 0};
            }

            /** @brief Returns the name of a SYCL backend as the device line prints it. */
            const char* backend_name(sycl::backend backend) noexcept
            {
                switch (backend)
                {
#if defined(SYCL_IMPLEMENTATION_ACPP)
                    case sycl::backend::ocl:
                        return "opencl";
                    case sycl::backend::level_zero:
                        return "level_zero";
                    case sycl::backend::cuda:
                        return "cuda";
                    case sycl::backend::hip:
                        return "hip";
#else
                    case sycl::backend::opencl:
                        return "opencl";
                    case sycl::backend::ext_oneapi_level_zero:
                        return "level_zero";
                    case sycl::backend::ext_oneapi_cuda:
                        return "cuda";
                    case sycl::backend::ext_oneapi_hip:
                        return "hip";
#endif
                    default:
                        return "other";
                }
            }

            /** @brief Returns the SYCL device of every descriptor, in order. */
            std::vector<sycl::device> devices_of(const std::vector<DeviceDescriptor>& descriptors)
            {
                std::vector<sycl::device> devices;
                devices.reserve(descriptors.size());
                for (const DeviceDescriptor& descriptor : descriptors)
                    devices.push_back(descriptor.device);
                return devices;
            }

            /** @brief Returns the description of every descriptor, in order. */
            std::vector<DeviceDescription>
            descriptions_of(std::vector<DeviceDescriptor>& descriptors)
            {
                std::vector<DeviceDescription> infos;
                infos.reserve(descriptors.size());
                for (DeviceDescriptor& descriptor : descriptors)
                    infos.push_back(std::move(descriptor.info));
                return infos;
            }
        } // namespace

        template <typename Visitor>
        void DeviceQueueSet::for_each_built_queue(Visitor&& visit)
        {
            for (std::size_t position = 0; position < slots_.size(); ++position)
            {
                LazyQueue& slot = slots_[position];
                if (slot.built.load(std::memory_order_acquire))
                    visit(infos_[position / K_FLAVOUR_COUNT], *slot.queue);
            }
        }

        DeviceQueueSet::DeviceQueueSet(std::vector<DeviceDescriptor> devices, bool profiling,
                                       Profile::Collector& collector)
            // Either helper may run first: each touches only its own field of a descriptor.
            : DeviceQueueSet(descriptions_of(devices),
                             std::make_unique<SYCLQueueFactory>(devices_of(devices)), profiling, collector)
        {
        }

        DeviceQueueSet::DeviceQueueSet(std::vector<DeviceDescription> devices,
                                       std::unique_ptr<QueueFactory> factory, bool profiling,
                                       Profile::Collector& collector)
            : factory_(std::move(factory)), collector_(collector)
        {
            SR_VERIFY(factory_ != nullptr, "A device set needs a queue factory.");
            SR_VERIFY(factory_->count() == devices.size(),
                      "A queue factory must hold one device per entry of the inventory.");
            const std::size_t device_count = devices.size();

            infos_.reserve(device_count);
            plain_offsets_.reserve(device_count);
            // Move-assigned, not resized: once_flag and atomic elements are not movable.
            slots_ = std::vector<LazyQueue>(device_count * K_FLAVOUR_COUNT);

            for (std::size_t index = 0; index < device_count; ++index)
            {
                DeviceDescription& info = devices[index];
                info.index = index;

                if (NUMARouteTable::placed_node(info.numa_node) != info.numa_node)
                {
                    SR_LOG_WARN(K_DEVICE_LOG_CATEGORY, "Device {} reported invalid NUMA {}. Falling back to NUMA 0 for "
                                "queue mapping.",
                                info.name, info.numa_node);
                    info.numa_node = 0;
                }

                // A non-CPU, non-GPU device gets an in-order queue (device/README.md).
                const QueueFlavour plain{factory_->needs_in_order(index), profiling};
                const std::size_t offset = offset_of(plain);

                info.driver_version = factory_->driver_version(index);
                SR_LOG_INFO(K_DEVICE_LOG_CATEGORY,
                            "Device: {} | Backend: {} | Driver: {} | NUMA: {} | Memory: {} MB | "
                            "Compute units: {}",
                            info.name, backend_name(info.backend),
                            info.driver_version, info.numa_node,
                            info.memory_bytes / (1024 * 1024), info.compute_units);

                plain_offsets_.push_back(static_cast<std::uint8_t>(offset));
                infos_.push_back(std::move(info));
            }

            std::vector<int> device_nodes;
            device_nodes.reserve(infos_.size());
            for (const DeviceDescription& info : infos_)
                device_nodes.push_back(info.numa_node);
            numa_routes_ = NUMARouteTable(device_nodes);
            log_numa_routes();
        }

        DeviceQueueSet::DeviceQueueSet(std::vector<DeviceDescription> host_devices,
                                       Profile::Collector& collector)
            : collector_(collector)
        {
            const std::size_t device_count = host_devices.size();

            // A set of host devices holds an inventory and no queue slot at all.
            infos_.reserve(device_count);
            for (std::size_t index = 0; index < device_count; ++index)
            {
                DeviceDescription& info = host_devices[index];
                info.index = index;
                if (NUMARouteTable::placed_node(info.numa_node) != info.numa_node)
                    info.numa_node = 0;
                infos_.push_back(std::move(info));
            }

            std::vector<int> device_nodes;
            device_nodes.reserve(infos_.size());
            for (const DeviceDescription& info : infos_)
                device_nodes.push_back(info.numa_node);
            numa_routes_ = NUMARouteTable(device_nodes);
        }

        DeviceQueueSet::~DeviceQueueSet()
        {
            for_each_built_queue([]([[maybe_unused]] const DeviceDescription& info, sycl::queue& built)
            {
                // A late async device error is logged, never thrown (device/README.md).
                const Result<void> drained =
                    SYCL::translate_exceptions([&built]() { built.wait_and_throw(); });
                if (!drained)
                    SR_LOG_WARN(K_DEVICE_LOG_CATEGORY, "Async device error on device {} ({}) during shutdown drain: {}; "
                                "the queue is released anyway.",
                                info.index, info.name, drained.error().message);
            });
        }

        std::size_t DeviceQueueSet::count() const noexcept
        {
            return infos_.size();
        }

        const std::vector<DeviceDescription>& DeviceQueueSet::devices() const noexcept
        {
            return infos_;
        }

        bool DeviceQueueSet::is_gpu(std::size_t index) const
        {
            require_index(index);
            return infos_[index].kind == DeviceKind::GPU;
        }

        bool DeviceQueueSet::shares_context(std::size_t first, std::size_t second) const
        {
            require_index(first);
            require_index(second);
            if (slots_.empty())
                return true;
            return plain_queue(first).get_context() == plain_queue(second).get_context();
        }

        std::uint64_t DeviceQueueSet::free_memory(std::size_t index) const
        {
            require_index(index);
            if (slots_.empty())
                return infos_[index].memory_bytes;
            try
            {
                const sycl::device device = plain_queue(index).get_device();
#if defined(SYCL_EXT_INTEL_DEVICE_INFO) && SYCL_EXT_INTEL_DEVICE_INFO >= 5
                if (device.has(sycl::aspect::ext_intel_free_memory))
                    return device.get_info<sycl::ext::intel::info::device::free_memory>();
#endif
                return device.get_info<sycl::info::device::global_mem_size>();
            }
            catch (const std::exception& error)
            {
                SR_LOG_DEBUG(K_DEVICE_LOG_CATEGORY, "cannot read the free memory of device {}: {}; the answer is 0",
                             index, error.what());
                return 0;
            }
        }

        sycl::queue& DeviceQueueSet::queue(std::size_t index)
        {
            require_queue(index);
            return plain_queue(index);
        }

        sycl::queue& DeviceQueueSet::queue(std::size_t index, QueueFlavour flavour)
        {
            require_queue(index);

            const std::size_t offset = offset_for(index, flavour);
            if (offset == plain_offsets_[index])
                return plain_queue(index);

            const sycl::context context = plain_queue(index).get_context();
            LazyQueue& slot = slots_[index * K_FLAVOUR_COUNT + offset];
            std::call_once(slot.once, [this, index, offset, flavour, &context, &slot]()
            {
                build_slot(slot, index, offset, &context);
                if (flavour_of(offset).in_order != flavour.in_order)
                    SR_LOG_DEBUG(K_DEVICE_LOG_CATEGORY,
                                 "Device {} ({}): an out-of-order queue was requested and an "
                                 "in-order one is served, since the device's plain queue is "
                                 "in order.",
                                 index, infos_[index].name);
            });
            return *slot.queue;
        }

        std::optional<std::size_t> DeviceQueueSet::device_of(const sycl::queue& queue) const noexcept
        {
            for (std::size_t position = 0; position < slots_.size(); ++position)
            {
                const LazyQueue& slot = slots_[position];
                if (slot.built.load(std::memory_order_acquire) && *slot.queue == queue)
                    return position / K_FLAVOUR_COUNT;
            }
            return std::nullopt;
        }

        bool DeviceQueueSet::has_profiling_queue(std::size_t index) const noexcept
        {
            if (index * K_FLAVOUR_COUNT >= slots_.size())
                return false;

            const LazyQueue* device_slots = &slots_[index * K_FLAVOUR_COUNT];
            return device_slots[K_PROFILING_OFFSET].built.load(std::memory_order_acquire)
                || device_slots[K_IN_ORDER_OFFSET + K_PROFILING_OFFSET].built.load(
                       std::memory_order_acquire);
        }

        std::size_t DeviceQueueSet::device_for_numa(int numa_node) const
        {
            return numa_routes_.device_for(numa_node);
        }

        sycl::queue& DeviceQueueSet::queue_or_numa_local(std::optional<std::size_t> device,
                                                         int fallback_numa)
        {
            return queue(numa_routes_.device_or_next(device, fallback_numa));
        }

        std::vector<sycl::queue> DeviceQueueSet::plain_queues() const
        {
            std::vector<sycl::queue> queues;
            const std::size_t devices_with_slots = slots_.size() / K_FLAVOUR_COUNT;
            queues.reserve(devices_with_slots);
            for (std::size_t index = 0; index < devices_with_slots; ++index)
                queues.push_back(plain_queue(index));
            return queues;
        }

        Result<void> DeviceQueueSet::wait_all()
        {
            SR_ZONE_FINE(collector_, "wait.queues");
            return first_failure_of([](sycl::queue& built) { built.wait_and_throw(); });
        }

        Result<void> DeviceQueueSet::raise_asynchronous_errors()
        {
            return first_failure_of([](sycl::queue& built) { built.throw_asynchronous(); });
        }

        template <typename Visit>
        Result<void> DeviceQueueSet::first_failure_of(Visit&& visit)
        {
            std::optional<Error> first;
            for_each_built_queue([&first, &visit](const DeviceDescription&, sycl::queue& built)
            {
                // The asynchronous handler rethrows here, inside the visit.
                Result<void> visited =
                    SYCL::translate_exceptions([&visit, &built]() { visit(built); });
                if (!visited && !first)
                    first = std::move(visited.error());
            });
            if (first)
                return make_error(std::move(*first));
            return {};
        }

        void DeviceQueueSet::require_index(std::size_t index) const
        {
            SR_VERIFY(index < infos_.size(),
                      ("Device index " + std::to_string(index) +
                       " is out of bounds; the set holds " + std::to_string(infos_.size()) +
                       " device(s).")
                          .c_str());
        }

        void DeviceQueueSet::require_queue(std::size_t index) const
        {
            require_index(index);
            SR_VERIFY(index * K_FLAVOUR_COUNT < slots_.size(),
                      ("Device " + std::to_string(index) + " (" + infos_[index].name +
                       ") is a host device and holds no queue; a host runtime submits no work "
                       "to a device.")
                          .c_str());
        }

        std::size_t DeviceQueueSet::offset_for(std::size_t index,
                                               QueueFlavour flavour) const noexcept
        {
            const bool plain_in_order = (plain_offsets_[index] & K_IN_ORDER_OFFSET) != 0;
            return offset_of(served_flavour(flavour, plain_in_order));
        }

        sycl::queue& DeviceQueueSet::plain_queue(std::size_t index) const
        {
            const std::size_t offset = plain_offsets_[index];
            LazyQueue& slot = slots_[index * K_FLAVOUR_COUNT + offset];
            std::call_once(slot.once, [this, index, offset, &slot]()
            {
                build_slot(slot, index, offset, nullptr);
            });
            return *slot.queue;
        }

        void DeviceQueueSet::build_slot(LazyQueue& slot, std::size_t index, std::size_t offset,
                                        const sycl::context* shared_context) const
        {
            const QueueFlavour flavour = flavour_of(offset);
            const auto started = std::chrono::steady_clock::now();
            slot.queue.emplace(factory_->make(index, flavour, shared_context));
            const double build_ms = std::chrono::duration<double, std::milli>(
                                        std::chrono::steady_clock::now() - started)
                                        .count();
            SR_LOG_DEBUG(K_DEVICE_LOG_CATEGORY,
                         "Device {} ({}): built a queue of flavour in_order={} profiling={} "
                         "in {} ms on first use.",
                         index, infos_[index].name, flavour.in_order, flavour.profiling,
                         SushiLog::fixed(build_ms, 3));
            // Stored last: readers that skip call_once read only this flag.
            slot.built.store(true, std::memory_order_release);
        }

        void DeviceQueueSet::log_numa_routes() const
        {
            const std::string empty_nodes = numa_routes_.empty_nodes();
            if (!empty_nodes.empty())
                SR_LOG_WARN(K_DEVICE_LOG_CATEGORY, "No device sits on NUMA node(s) {}; a request for one of them is "
                            "served from all {} devices in rotation.",
                            empty_nodes, infos_.size());

            SR_LOG_INFO(K_DEVICE_LOG_CATEGORY, "Device set ready. Total devices: {}, NUMA domains: {}. A NUMA id outside "
                        "[0, {}) is served from all devices in rotation.",
                        infos_.size(), numa_routes_.populated_count(), numa_routes_.node_count());
        }
    } // namespace Device
} // namespace SushiRuntime
