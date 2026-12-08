/**************************************************************************/
/* test_energy_objective.cpp                                              */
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
 * @file test_energy_objective.cpp
 * @brief Tests energy_of() and EnergyObjective, alone and as the objective of ListSchedulingPartitioner.
 * @see tests/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <memory>
#include <optional>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/partitioning/energy_objective.hpp>
#include <SushiRuntime/partitioning/list_scheduling_partitioner.hpp>
#include <SushiRuntime/partitioning/static_part_times.hpp>
#include <SushiRuntime/partitioning/time_objective.hpp>

#include "support/partition_problem_builder.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Returns the node whole on a 200 W GPU for 1 s: 200 J. */
    SplitOutcome whole_on_gpu()
    {
        return SplitOutcome{1.0, {ExecutorBusy{1.0, 200.0}}};
    }

    /** @brief Returns the node cut between the GPU and a CPU of cpu_watts, each busy 0.6 s. */
    SplitOutcome split_with_cpu(std::optional<double> cpu_watts)
    {
        return SplitOutcome{0.6, {ExecutorBusy{0.6, 200.0}, ExecutorBusy{0.6, cpu_watts}}};
    }

    /** @brief Tests that Energy refuses a cut Time takes: 0.6 s is shorter, 210 J is more than 200 J. */
    TEST(Small_EnergyObjective, RefusesAFasterCutThatSpendsMoreEnergy)
    {
        EXPECT_TRUE(TimeObjective().is_accepted(whole_on_gpu(), split_with_cpu(150.0)));
        EXPECT_FALSE(EnergyObjective().is_accepted(whole_on_gpu(), split_with_cpu(150.0)));
    }

    /** @brief Tests that Energy takes a cut whose sum falls: a 50 W CPU gives 120 J plus 30 J. */
    TEST(Small_EnergyObjective, TakesACutWhoseSumFalls)
    {
        EXPECT_TRUE(EnergyObjective().is_accepted(whole_on_gpu(), split_with_cpu(50.0)));
    }

    /** @brief Tests that an executor with no stated power costs infinity, so it is never preferred. */
    TEST(Small_EnergyObjective, NeverPrefersAnExecutorWithNoStatedPower)
    {
        EXPECT_FALSE(energy_of(split_with_cpu(std::nullopt).busy).has_value());
        EXPECT_FALSE(EnergyObjective().is_accepted(whole_on_gpu(), split_with_cpu(std::nullopt)));
    }

    /** @brief Tests that an idle executor with no stated power costs nothing. */
    TEST(Small_EnergyObjective, AnIdleExecutorWithNoPowerCostsNothing)
    {
        EXPECT_DOUBLE_EQ(EnergyObjective().cost_of(SplitOutcome{2.0, {ExecutorBusy{2.0, 10.0}, ExecutorBusy{0.0, std::nullopt}}}),
                         20.0);
    }

    /** @brief Returns a cost model with one round_profile per speed, each with the power beside it. */
    std::shared_ptr<const CostModel> powered_model(const std::vector<double>& speeds,
                                                   const std::vector<std::optional<double>>& watts)
    {
        DeviceProfileSet profiles;
        for (std::size_t index = 0; index < speeds.size(); ++index)
        {
            DeviceProfile profile = round_profile(speeds[index]);
            profile.power_watts = watts[index];
            profiles.set(host_key(static_cast<std::uint32_t>(index + 1)), profile);
        }
        return std::make_shared<const CostModel>(profiles);
    }

    /** @brief Returns the plan of one 1 000 000-operation node of 100 rows over two devices of costs, judged by objective. */
    PartitionAssignment planned(std::shared_ptr<const CostModel> costs, std::shared_ptr<const SplitObjective> objective)
    {
        PartitionProblem problem;
        add_devices(problem, 2);
        PartitionNode node;
        node.cost.operations = 1000000;
        node.writes.push_back(add_buffer(problem, 100));
        problem.nodes.push_back(node);
        problem.nodes[0].split = sliced_split(problem, 0, 0, 100);
        const auto times = std::make_shared<const StaticPartTimes>(costs);
        Result<PartitionAssignment, PartitionRefusal> result =
            ListSchedulingPartitioner(std::move(costs), times, std::move(objective)).partition(problem);
        EXPECT_TRUE(result.has_value());
        return result.has_value() ? result.value() : PartitionAssignment{};
    }

    /**
     * @brief Tests that the partitioner under Energy keeps whole a node it cuts under Time.
     *
     * Whole on the 200 W device the node takes 250 s, 50 000 J. Cut 67 to 33 it takes 167.5 s there and
     * 165 s on the 1000 W device: shorter, but 198 500 J.
     */
    TEST(Small_EnergyObjective, ThePartitionerKeepsWholeANodeTimeWouldCut)
    {
        const auto costs = powered_model({2.0, 1.0}, {200.0, 1000.0});

        EXPECT_EQ(planned(costs, std::make_shared<const TimeObjective>()).splits.size(), 1u);
        EXPECT_TRUE(planned(costs, std::make_shared<const EnergyObjective>()).splits.empty());
    }

    /** @brief Tests that the partitioner under Energy gives a device with no stated power nothing. */
    TEST(Small_EnergyObjective, ThePartitionerGivesADeviceWithNoPowerNothing)
    {
        const PartitionAssignment assignment =
            planned(powered_model({2.0, 1.0}, {200.0, std::nullopt}), std::make_shared<const EnergyObjective>());

        EXPECT_TRUE(assignment.splits.empty());
        ASSERT_EQ(assignment.node_devices.size(), 1u);
        EXPECT_EQ(assignment.node_devices[0], host_key(1));
    }
} // namespace
