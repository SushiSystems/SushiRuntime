/**************************************************************************/
/* target_pick.cpp                                                        */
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
 * @file target_pick.cpp
 * @brief Implements the pick of a worker by the target of a placement rule.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/target_pick.hpp>

#include <optional>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/placement/placement_rule.hpp>
#include <SushiRuntime/placement/placement_target_matching.hpp>

#include <SushiRuntime/offload_coordination/worker_chooser.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Finds the first worker with room that a target names. */
            class TargetChooser final : public WorkerChooser
            {
                public:
                    /** @brief Builds the chooser of one pick; the target outlives it. */
                    TargetChooser(const PlacementTarget& target, OperationID operation) noexcept
                        : target_(target), operation_(operation)
                    {

                    }

                    /** @brief Returns the first match with room and notes the matches without. */
                    [[nodiscard]] std::optional<std::size_t>
                    choose(SushiRuntime::span<const WorkerOffer> offers) override
                    {
                        for (std::size_t index = 0; index < offers.size(); ++index)
                        {
                            const WorkerOffer& offer = offers[index];

                            // A worker that takes no task never frees a slot to wait for.
                            if (offer.max_jobs == 0 || !offer.runs(operation_))
                                continue;

                            const std::optional<std::size_t> device =
                                device_on(target_, *offer.load.facts);
                            if (!device.has_value())
                                continue;

                            if (!offer.has_room())
                            {
                                is_busy_ = true;
                                continue;
                            }

                            device_index_ = *device;
                            return index;
                        }
                        return std::nullopt;
                    }

                    /** @brief Returns whether a match was at its max_jobs. */
                    [[nodiscard]] bool is_busy() const noexcept
                    {
                        return is_busy_;
                    }

                    /** @brief Returns the device of the chosen worker. */
                    [[nodiscard]] std::size_t device_index() const noexcept
                    {
                        return device_index_;
                    }

                private:
                    /// @brief The machine and the device the rule names.
                    const PlacementTarget& target_;

                    /// @brief The operation the worker needs a kernel for.
                    OperationID operation_;

                    /// @brief Set when a match had no room.
                    bool is_busy_ = false;

                    /// @brief The device of the chosen worker.
                    std::size_t device_index_ = 0;
            };
        } // namespace

        TargetPick pick_by_target(WorkerDirectory& directory, const PlacementTarget& target,
                                  OperationID operation)
        {
            TargetChooser chooser(target, operation);
            const std::optional<PeerID> worker = directory.take_slot(chooser);

            TargetPick pick;
            if (worker.has_value())
            {
                pick.status = TargetStatus::Picked;
                pick.worker = *worker;
                pick.device_index = chooser.device_index();
            }
            else if (chooser.is_busy())
            {
                pick.status = TargetStatus::Busy;
            }
            return pick;
        }
    } // namespace Distributed
} // namespace SushiRuntime
