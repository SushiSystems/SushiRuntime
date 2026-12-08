/**************************************************************************/
/* part_executor.hpp                                                      */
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
 * @file part_executor.hpp
 * @brief Declares PartPlace, the place one part of a split node runs: a device of this machine or of a worker.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <tuple>
#include <type_traits>
#include <variant>

#include <SushiRuntime/handle/device_key.hpp>

namespace SushiRuntime
{
    /** @brief Names a queue of this machine by its index into the runtime's device set. */
    struct LocalQueue
    {
        std::size_t index = 0; /**< Index into the runtime's device set. */

        /** @brief Returns whether both name the same queue. */
        [[nodiscard]] constexpr bool operator==(const LocalQueue& other) const noexcept
        {
            return index == other.index;
        }

        /** @brief Returns whether this queue orders before @p other. */
        [[nodiscard]] constexpr bool operator<(const LocalQueue& other) const noexcept
        {
            return index < other.index;
        }
    };

    /** @brief Names a device of this machine by its key. */
    struct LocalDevice
    {
        DeviceKey device; /**< The device. */

        /** @brief Returns whether both name the same device. */
        [[nodiscard]] bool operator==(const LocalDevice& other) const noexcept
        {
            return device == other.device;
        }

        /** @brief Returns whether this device orders before @p other. */
        [[nodiscard]] bool operator<(const LocalDevice& other) const noexcept
        {
            return device < other.device;
        }
    };

    /** @brief Names a device of a worker machine: the worker's connection and the device's key there. */
    struct WorkerDevice
    {
        std::uint32_t worker = 0; /**< The worker's connection id, as the transport numbers its peers. */
        DeviceKey device;         /**< The device, as the worker reported it. */

        /** @brief Returns whether both name the same device of the same worker. */
        [[nodiscard]] bool operator==(const WorkerDevice& other) const noexcept
        {
            return worker == other.worker && device == other.device;
        }

        /** @brief Returns whether this device orders before @p other: worker, then device. */
        [[nodiscard]] bool operator<(const WorkerDevice& other) const noexcept
        {
            return std::tie(worker, device) < std::tie(other.worker, other.device);
        }
    };

    /**
     * @brief Names where one part of a split node runs: a place on this machine, or a device of a worker.
     *
     * The two alternatives are distinct types, so a worker's device is never read as a local index.
     * The set is closed: a part runs on this machine or on another one.
     * @tparam Local How this machine names the place: LocalQueue at dispatch, LocalDevice in a plan.
     */
    template <typename Local>
    class PartPlace
    {
        public:
            /** @brief Names the default Local place of this machine. */
            PartPlace() = default;

            /** @brief Names @p local, a place on this machine. */
            explicit PartPlace(Local local) noexcept : place_(local)
            {
            }

            /** @brief Names @p remote, a device of a worker. */
            explicit PartPlace(WorkerDevice remote) noexcept : place_(remote)
            {
            }

            /**
             * @brief Names @p device of this machine; a plan reads a bare device key as a device of this machine.
             * @tparam L Local; the constructor exists only when Local is LocalDevice.
             */
            template <typename L = Local, typename = std::enable_if_t<std::is_same<L, LocalDevice>::value>>
            PartPlace(const DeviceKey& device) noexcept : place_(LocalDevice{device})
            {
            }

            /** @brief Returns the place on this machine, or null when a worker runs the part. */
            [[nodiscard]] const Local* local() const noexcept
            {
                return std::get_if<Local>(&place_);
            }

            /** @brief Returns the worker's device, or null when this machine runs the part. */
            [[nodiscard]] const WorkerDevice* worker() const noexcept
            {
                return std::get_if<WorkerDevice>(&place_);
            }

            /** @brief Returns whether both name the same place. */
            [[nodiscard]] friend bool operator==(const PartPlace& left, const PartPlace& right) noexcept
            {
                return left.place_ == right.place_;
            }

            /** @brief Returns whether the places differ. */
            [[nodiscard]] friend bool operator!=(const PartPlace& left, const PartPlace& right) noexcept
            {
                return !(left == right);
            }

            /** @brief Returns whether @p left orders before @p right: every place of this machine first. */
            [[nodiscard]] friend bool operator<(const PartPlace& left, const PartPlace& right) noexcept
            {
                return left.place_ < right.place_;
            }

        private:
            std::variant<Local, WorkerDevice> place_; /**< The place. */
    };

    /** @brief Names where dispatch hands a part: a queue of this machine or a device of a worker. */
    using PartExecutor = PartPlace<LocalQueue>;

    /** @brief Names where a plan places a part: a device of this machine or a device of a worker. */
    using PlannedExecutor = PartPlace<LocalDevice>;

    /** @brief Returns the device @p executor names, on this machine or on its worker. */
    [[nodiscard]] inline const DeviceKey& device_of(const PlannedExecutor& executor) noexcept
    {
        if (const LocalDevice* local = executor.local())
            return local->device;
        return executor.worker()->device;
    }

    /**
     * @brief Returns the stable text form of @p executor: the device key's text, prefixed by `worker <id>/` on a worker.
     *
     * Example: `worker 3/host:none:00000000000000000000000000000000:0`.
     */
    [[nodiscard]] inline std::string to_text(const PlannedExecutor& executor)
    {
        if (const WorkerDevice* remote = executor.worker())
            return "worker " + std::to_string(remote->worker) + "/" + to_text(remote->device);
        return to_text(executor.local()->device);
    }
} // namespace SushiRuntime
