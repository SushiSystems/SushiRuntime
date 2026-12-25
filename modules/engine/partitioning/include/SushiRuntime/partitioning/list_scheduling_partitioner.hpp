/**************************************************************************/
/* list_scheduling_partitioner.hpp                                        */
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
 * @file list_scheduling_partitioner.hpp
 * @brief Declares ListSchedulingPartitioner, the Partitioner that ranks, places, refines and checks the floor.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/device_profile/cost_model.hpp>
#include <SushiRuntime/partitioning/part_time_source.hpp>
#include <SushiRuntime/partitioning/partitioner.hpp>
#include <SushiRuntime/partitioning/split_objective.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /**
         * @brief Shares a graph across executors by list scheduling in the manner of HEFT.
         *
         * Nodes go by upward rank to the executor that finishes them earliest within capacity, move
         * to a neighbour's executor while the step falls, and the floor replaces a slower plan. A split
         * is sized from its source's part times and taken when the node fits no pool whole, or when
         * its SplitObjective accepts it; modules/engine/partitioning/README.md.
         */
        class SUSHIRUNTIME_API ListSchedulingPartitioner final : public Partitioner
        {
            public:
                /**
                 * @brief Builds a partitioner priced by costs that sizes parts from times and judges cuts by objective.
                 *
                 * A null objective takes no cut, so every node runs whole.
                 * @param costs Must not be null.
                 * @param times Must not be null.
                 */
                ListSchedulingPartitioner(std::shared_ptr<const CostModel> costs,
                                          std::shared_ptr<const PartTimeSource> times,
                                          std::shared_ptr<const SplitObjective> objective);

                /** @brief Builds a partitioner priced by costs, which must not be null, that sizes parts from their static rates under TimeObjective. */
                explicit ListSchedulingPartitioner(std::shared_ptr<const CostModel> costs);

                [[nodiscard]] Result<PartitionAssignment, PartitionRefusal> partition(
                    const PartitionProblem& problem) const override;

            private:
                /// @brief The frozen cost model.
                std::shared_ptr<const CostModel> costs_;

                /// @brief The time by size and launch latency of each executor.
                std::shared_ptr<const PartTimeSource> times_;

                /// @brief What a cut must make smaller to be taken; null takes none.
                std::shared_ptr<const SplitObjective> objective_;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
