/**************************************************************************/
/* profile_store.cpp                                                      */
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
 * @file profile_store.cpp
 * @brief Implements ProfileStore.
 * @see modules/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partition_session/profile_store.hpp>

#include <utility>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/device_profile/profile_fold.hpp>
#include <SushiRuntime/partitioning/static_part_times.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        ProfileStore::ProfileStore(std::shared_ptr<const CostModel> model) noexcept : model_(std::move(model))
        {
        }

        std::shared_ptr<const CostModel> ProfileStore::model() const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            return model_;
        }

        bool ProfileStore::seed(std::shared_ptr<const CostModel> model)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (model_ != nullptr || model == nullptr)
                return false;
            model_ = std::move(model);
            return true;
        }

        std::shared_ptr<const CostModel> ProfileStore::fold(const std::vector<DispatchObservation>& observed)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            SR_VERIFY(model_ != nullptr, "ProfileStore::fold(): the store holds no profiles; check model().");
            if (observed.empty())
                return model_;
            model_ = std::make_shared<const CostModel>(fold_observations(model_->profiles(), observed));
            for (const DispatchObservation& observation : observed)
                buckets_.record(observation.device, observation.cost.kind, observation.cost.operations,
                                observation.seconds);
            return model_;
        }

        void ProfileStore::record_launch(const PlannedExecutor& device, double seconds)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            buckets_.record_launch(device, seconds);
        }

        SpeedCurve ProfileStore::curve(const PlannedExecutor& device, OperationKind kind) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            SpeedCurve measured = buckets_.curve(device, kind);
            if (!measured.is_empty() || model_ == nullptr)
                return measured;
            return static_curve(*model_, device, kind);
        }

        double ProfileStore::launch_seconds(const PlannedExecutor& device) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            return buckets_.launch_seconds(device).value_or(0.0);
        }

        std::optional<double> ProfileStore::dispatch_seconds(const DeviceKey& device, const NodeCost& cost) const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            const SpeedCurve measured = buckets_.curve(device, cost.kind);
            if (!measured.is_empty())
                return measured.seconds(static_cast<double>(cost.operations));
            if (model_ == nullptr)
                return std::nullopt;
            return model_->node_time(device, cost);
        }

        Result<bool> ProfileStore::fold_into_file(PartitionLedger& ledger, const std::filesystem::path& path)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            return ledger.fold_into(path);
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
