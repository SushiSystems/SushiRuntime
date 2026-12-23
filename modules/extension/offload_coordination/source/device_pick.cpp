/**************************************************************************/
/* device_pick.cpp                                                        */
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
 * @file device_pick.cpp
 * @brief Implements the pick of the worker's device a plan placed a part on.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/device_pick.hpp>

#include <algorithm>
#include <vector>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/machine/part_executor.hpp>

#include <SushiRuntime/offload_coordination/worker_chooser.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Finds one worker and one device of it. */
            class DeviceChooser final : public WorkerChooser
            {
                public:
                    /** @brief Builds the chooser of one pick; the device outlives it. */
                    explicit DeviceChooser(const WorkerDevice& device) noexcept : device_(device)
                    {

                    }

                    /** @brief Returns the worker when it is given parts and has the device. */
                    [[nodiscard]] std::optional<std::size_t>
                    choose(SushiRuntime::span<const WorkerOffer> offers) override
                    {
                        const auto offer = std::find_if(
                            offers.begin(), offers.end(),
                            [this](const WorkerOffer& entry)
                            {
                                return entry.load.worker_id == static_cast<int>(device_.worker);
                            });
                        if (offer == offers.end() || !offer->runs_parts)
                            return std::nullopt;

                        const std::vector<DeviceFacts>& devices = offer->load.facts->devices;
                        const auto device = std::find_if(devices.begin(), devices.end(),
                                                         [this](const DeviceFacts& facts)
                                                         {
                                                             return facts.key == device_.device;
                                                         });
                        if (device == devices.end())
                            return std::nullopt;

                        device_index_ = static_cast<std::size_t>(device - devices.begin());
                        return static_cast<std::size_t>(offer - offers.begin());
                    }

                    /** @brief Returns the index of the device in the worker's own list. */
                    [[nodiscard]] std::size_t device_index() const noexcept
                    {
                        return device_index_;
                    }

                private:
                    /// @brief The worker and the device the plan names.
                    const WorkerDevice& device_;

                    /// @brief The index of the device in the worker's own list.
                    std::size_t device_index_ = 0;
            };
        } // namespace

        std::optional<std::size_t> pick_by_device(WorkerDirectory& directory,
                                                  const WorkerDevice& device)
        {
            DeviceChooser chooser(device);
            if (!directory.take_slot(chooser).has_value())
                return std::nullopt;
            return chooser.device_index();
        }
    } // namespace Distributed
} // namespace SushiRuntime
