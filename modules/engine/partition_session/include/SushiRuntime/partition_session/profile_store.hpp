/**************************************************************************/
/* profile_store.hpp                                                      */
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
 * @file profile_store.hpp
 * @brief Declares ProfileStore, the one owner of a runtime's device profiles in memory and in its profile file.
 * @see modules/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <filesystem>
#include <memory>
#include <mutex>
#include <optional>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/node_cost.hpp>
#include <SushiRuntime/core/operation_kind.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/device_profile/cost_model.hpp>
#include <SushiRuntime/device_profile/dispatch_observation.hpp>
#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/partition_session/partition_ledger.hpp>
#include <SushiRuntime/partitioning/part_time_buckets.hpp>
#include <SushiRuntime/partitioning/part_time_source.hpp>
#include <SushiRuntime/partitioning/speed_curve.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /**
         * @brief Holds the cost model every session of a runtime prices with, and folds what each measured into it.
         *
         * The sessions of two graphs may reach a horizon at once, so each fold, in memory or into the
         * profile file, takes the store's lock. A fold happens at a horizon, never per dispatch.
         */
        class SUSHIRUNTIME_API ProfileStore final : public PartTimeSource
        {
            public:
                /** @brief Builds a store over model; null holds no profiles until seed(), and no session plans on its own. */
                explicit ProfileStore(std::shared_ptr<const CostModel> model) noexcept;

                /** @brief Returns the model in memory: the one read at create with every fold since; null when none. */
                [[nodiscard]] std::shared_ptr<const CostModel> model() const;

                /** @brief Sets model as the model in memory when the store holds none; returns whether it did. */
                bool seed(std::shared_ptr<const CostModel> model);

                /**
                 * @brief Folds observed into the model in memory and into the size buckets, and returns the new model.
                 * @pre model() is not null.
                 */
                [[nodiscard]] std::shared_ptr<const CostModel> fold(const std::vector<DispatchObservation>& observed);

                /** @brief Folds one measured launch latency of device, in seconds. */
                void record_launch(const PlannedExecutor& device, double seconds);

                /**
                 * @brief Returns the seconds of device and kind by operations.
                 *
                 * The measured size buckets when the kind has any on device; otherwise the static profile's
                 * constant rate for the kind; empty when device has no profile or a rate of zero.
                 */
                [[nodiscard]] SpeedCurve curve(const PlannedExecutor& device, OperationKind kind) const override;

                /** @brief Returns the weighted launch latency of device; zero when none was measured. */
                [[nodiscard]] double launch_seconds(const PlannedExecutor& device) const override;

                /**
                 * @brief Returns the modelled seconds of one dispatch of cost on device.
                 *
                 * The measured size buckets of its kind when there are any, otherwise CostModel::node_time().
                 * @return Nothing when neither prices it.
                 */
                [[nodiscard]] std::optional<double> dispatch_seconds(const DeviceKey& device, const NodeCost& cost) const;

                /** @brief Folds what ledger holds unfolded into the profile file at path; see PartitionLedger::fold_into(). */
                [[nodiscard]] Result<bool> fold_into_file(PartitionLedger& ledger, const std::filesystem::path& path);

            private:
                /// @brief Guards model_, buckets_ and the profile file.
                mutable std::mutex mutex_;

                /// @brief The model in memory; null when no profile file was read and none was seeded.
                std::shared_ptr<const CostModel> model_;

                /// @brief The measured time of each device and kind by size, and each device's launch latency.
                PartTimeBuckets buckets_;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
