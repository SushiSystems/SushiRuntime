/**************************************************************************/
/* test_split_sizing.cpp                                                  */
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
 * @file test_split_sizing.cpp
 * @brief Tests size_split(): parts sized by speed to one finish time, at most one per device, covering the axis.
 * @see tests/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <limits>
#include <memory>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/partitioning/executor_link.hpp>
#include <SushiRuntime/partitioning/split_sizing.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Returns the summed length of parts, and checks that they are contiguous and in slice order. */
    std::uint64_t covered(const std::vector<SizedPart>& parts)
    {
        std::uint64_t next = 0;
        for (std::size_t index = 0; index < parts.size(); ++index)
        {
            EXPECT_EQ(parts[index].part.begin, next);
            EXPECT_EQ(parts[index].part.index, index);
            EXPECT_EQ(parts[index].part.count, parts.size());
            next = parts[index].part.end;
        }
        return next;
    }

    /** @brief Tests that the parts are sized by speed and sum to the extent. */
    TEST(Small_SplitSizing, PartsSizedBySpeedSumToTheExtent)
    {
        const std::vector<SizedPart> parts = size_split(2, 90, {1.0, 0.5});

        ASSERT_EQ(parts.size(), 2u);
        EXPECT_EQ(parts[0].device, 0u);
        EXPECT_EQ(parts[0].part.end - parts[0].part.begin, 30u);
        EXPECT_EQ(parts[1].device, 1u);
        EXPECT_EQ(parts[1].part.end - parts[1].part.begin, 60u);
        EXPECT_EQ(parts[0].part.axis, 2u);
        EXPECT_EQ(covered(parts), 90u);
    }

    /** @brief Tests that the remainder of the rounding goes to the fastest device, the first of equals. */
    TEST(Small_SplitSizing, TheRemainderGoesToTheFastestDevice)
    {
        const std::vector<SizedPart> parts = size_split(0, 10, {1.0, 1.0, 1.0});

        ASSERT_EQ(parts.size(), 3u);
        EXPECT_EQ(parts[0].part.end - parts[0].part.begin, 4u);
        EXPECT_EQ(parts[1].part.end - parts[1].part.begin, 3u);
        EXPECT_EQ(parts[2].part.end - parts[2].part.begin, 3u);
        EXPECT_EQ(covered(parts), 10u);
    }

    /** @brief Tests that no device gets more than one part and one that cannot run the node gets none. */
    TEST(Small_SplitSizing, OnePartPerDeviceAtMost)
    {
        const double never = std::numeric_limits<double>::infinity();
        const std::vector<SizedPart> parts = size_split(0, 1000, {2.0, never, 1.0, 4.0});

        ASSERT_EQ(parts.size(), 3u);
        EXPECT_EQ(parts[0].device, 0u);
        EXPECT_EQ(parts[1].device, 2u);
        EXPECT_EQ(parts[2].device, 3u);
        EXPECT_EQ(covered(parts), 1000u);
    }

    /** @brief Tests that an axis shorter than the device count leaves the slow devices without a part. */
    TEST(Small_SplitSizing, AShortAxisGivesFewerParts)
    {
        const std::vector<SizedPart> parts = size_split(0, 1, {1.0, 2.0});

        ASSERT_EQ(parts.size(), 1u);
        EXPECT_EQ(parts[0].device, 0u);
        EXPECT_EQ(covered(parts), 1u);
    }

    /** @brief Tests that equal inputs give equal parts. */
    TEST(Small_SplitSizing, EqualInputsGiveEqualParts)
    {
        const std::vector<SizedPart> first = size_split(1, 12345, {0.3, 0.7, 0.11});
        const std::vector<SizedPart> second = size_split(1, 12345, {0.3, 0.7, 0.11});

        ASSERT_EQ(first.size(), second.size());
        for (std::size_t index = 0; index < first.size(); ++index)
        {
            EXPECT_EQ(first[index].device, second[index].device);
            EXPECT_EQ(first[index].part, second[index].part);
        }
    }

    /** @brief Tests that a zero extent or no usable device gives no part. */
    TEST(Small_SplitSizing, NothingToCutGivesNoPart)
    {
        EXPECT_TRUE(size_split(0, 0, {1.0}).empty());
        EXPECT_TRUE(size_split(0, 10, {std::numeric_limits<double>::infinity()}).empty());
        EXPECT_TRUE(size_split(0, 10, {}).empty());
    }

    /** @brief Holds the cost of one operation and no byte per unit of the axis. */
    const PartCost K_PER_UNIT{CostTerm{0, 1, 0}, CostTerm{}};

    /** @brief Returns an executor of a constant rate, with no launch and no transfer. */
    SplitExecutor constant_executor(double seconds_per_unit)
    {
        return SplitExecutor{SpeedCurve::constant(seconds_per_unit), 0.0, nullptr};
    }

    /** @brief Returns an executor whose curve passes through two measured sizes. */
    SplitExecutor bent_executor(double small_units, double small_seconds, double large_units, double large_seconds)
    {
        SpeedCurve curve;
        curve.set_point(small_units, small_seconds);
        curve.set_point(large_units, large_seconds);
        return SplitExecutor{curve, 0.0, nullptr};
    }

    /** @brief Returns the length of part. */
    std::uint64_t length_of(const SizedPart& part)
    {
        return part.part.end - part.part.begin;
    }

    /**
     * @brief Tests that two bent curves are sized to one finish time.
     *
     * A runs 10 units in 1 s and 100 in 4 s; B runs 20 in 1 s and 100 in 3 s. Between the points
     * a = 10 + 30 (T - 1) and b = 20 + 40 (T - 1); a + b = 100 gives T = 2, a = 40, b = 60.
     */
    TEST(Small_SplitSizing, TwoBentCurvesAreSizedToOneFinishTime)
    {
        const std::vector<SizedPart> parts =
            size_split(0, 100, 1, K_PER_UNIT, {bent_executor(10.0, 1.0, 100.0, 4.0), bent_executor(20.0, 1.0, 100.0, 3.0)});

        ASSERT_EQ(parts.size(), 2u);
        EXPECT_EQ(length_of(parts[0]), 40u);
        EXPECT_EQ(length_of(parts[1]), 60u);
        EXPECT_EQ(covered(parts), 100u);
    }

    /** @brief Tests that constant speeds give the proportional shares the time-based size_split() gives. */
    TEST(Small_SplitSizing, ConstantSpeedsGiveTheProportionalShares)
    {
        const std::vector<SizedPart> curved = size_split(0, 100, 1, K_PER_UNIT, {constant_executor(0.01), constant_executor(0.04)});
        const std::vector<SizedPart> proportional = size_split(0, 100, {1.0, 4.0});

        ASSERT_EQ(curved.size(), 2u);
        EXPECT_EQ(length_of(curved[0]), 80u);
        EXPECT_EQ(length_of(curved[1]), 20u);
        ASSERT_EQ(proportional.size(), curved.size());
        EXPECT_EQ(curved[0].part, proportional[0].part);
        EXPECT_EQ(curved[1].part, proportional[1].part);
    }

    /** @brief Tests that a cut falls on the grain and the parts still cover the extent. */
    TEST(Small_SplitSizing, CutsFallOnTheGrainAndTheSumStaysTheExtent)
    {
        const std::vector<SizedPart> parts = size_split(0, 100, 8, K_PER_UNIT, {constant_executor(0.01), constant_executor(0.01)});

        ASSERT_EQ(parts.size(), 2u);
        EXPECT_EQ(parts[0].part.end, 48u);
        EXPECT_EQ(parts[0].part.end % 8, 0u);
        EXPECT_EQ(covered(parts), 100u);
    }

    /**
     * @brief Tests that an executor whose share computes in less than its launch is dropped and the rest still sums.
     *
     * A, B and C run 0.01 s a unit and C launches in 0.4 s: equal finish gives C 6.67 units, 0.067 s of work
     * under its 0.4 s launch, so C is dropped and A and B take 50 each.
     */
    TEST(Small_SplitSizing, AShareBelowItsLaunchIsDroppedAndTheRestSumsToTheExtent)
    {
        SplitExecutor late = constant_executor(0.01);
        late.launch_seconds = 0.4;

        const std::vector<SizedPart> parts =
            size_split(0, 100, 1, K_PER_UNIT, {constant_executor(0.01), constant_executor(0.01), late});

        ASSERT_EQ(parts.size(), 2u);
        EXPECT_EQ(parts[0].device, 0u);
        EXPECT_EQ(parts[1].device, 1u);
        EXPECT_EQ(length_of(parts[0]), 50u);
        EXPECT_EQ(length_of(parts[1]), 50u);
        EXPECT_EQ(covered(parts), 100u);
    }

    /** @brief Tests that an executor with no curve gets no part and a zero extent gives none. */
    TEST(Small_SplitSizing, AnExecutorWithNoCurveGetsNoPart)
    {
        const std::vector<SizedPart> parts = size_split(0, 10, 1, K_PER_UNIT, {SplitExecutor{}, constant_executor(1.0)});

        ASSERT_EQ(parts.size(), 1u);
        EXPECT_EQ(parts[0].device, 1u);
        EXPECT_TRUE(size_split(0, 0, 1, K_PER_UNIT, {constant_executor(1.0)}).empty());
    }

    /**
     * @brief Tests that the rows of a triangle store are cut where the work, not the row count, is equal.
     *
     * Row u holds u elements, so rows [0, 71) hold 2485 and [71, 100) hold 2465 of the 4950; a cut at
     * 70 would leave 2535 on the second executor.
     */
    TEST(Small_SplitSizing, TriangleStoreCutsBalanceWorkNotRows)
    {
        const PartCost triangle{CostTerm{0, 0, 1}, CostTerm{}};

        const std::vector<SizedPart> parts =
            size_split(0, 100, 1, triangle, {constant_executor(1.0), constant_executor(1.0)});

        ASSERT_EQ(parts.size(), 2u);
        EXPECT_EQ(parts[0].part.end, 71u);
        EXPECT_EQ(covered(parts), 100u);
    }

    /** @brief Charges a fixed number of seconds per byte, with a latency, to stand for a worker's link. */
    class PerByteLink final : public ExecutorLink
    {
        public:
            /** @brief Builds a link of latency seconds plus seconds_per_byte for each byte. */
            PerByteLink(double latency, double seconds_per_byte) : latency_(latency), seconds_per_byte_(seconds_per_byte)
            {

            }

            [[nodiscard]] double transfer_seconds(std::uint64_t bytes) const override
            {
                return bytes == 0 ? 0.0 : latency_ + seconds_per_byte_ * static_cast<double>(bytes);
            }

        private:
            /// @brief Seconds before the first byte.
            double latency_;

            /// @brief Seconds each byte adds.
            double seconds_per_byte_;
    };

    /** @brief Holds one operation and one byte per unit of the axis. */
    const PartCost K_ONE_BYTE_PER_UNIT{CostTerm{0, 1, 0}, CostTerm{0, 1, 0}};

    /** @brief Returns an executor of 0.01 s an operation reached over link. */
    SplitExecutor linked_executor(std::shared_ptr<const ExecutorLink> link)
    {
        return SplitExecutor{SpeedCurve::constant(0.01), 0.0, std::move(link)};
    }

    /** @brief Tests that an executor behind a link that costs nothing is sized exactly as a local one. */
    TEST(Small_SplitSizing, ALocalAndARemoteExecutorAreSizedByTheSameCode)
    {
        const std::vector<SizedPart> local =
            size_split(0, 100, 1, K_ONE_BYTE_PER_UNIT, {linked_executor(nullptr), linked_executor(nullptr)});
        const std::vector<SizedPart> remote = size_split(
            0, 100, 1, K_ONE_BYTE_PER_UNIT,
            {linked_executor(nullptr), linked_executor(std::make_shared<const PerByteLink>(0.0, 0.0))});

        ASSERT_EQ(local.size(), remote.size());
        for (std::size_t index = 0; index < local.size(); ++index)
            EXPECT_EQ(local[index].part, remote[index].part);
    }

    /** @brief Tests that a link of 0.005 s a byte makes a unit cost 0.015 s remotely, so the shares go 60 to 40. */
    TEST(Small_SplitSizing, ALinkThatChargesPerByteShrinksItsExecutorsShare)
    {
        const std::vector<SizedPart> parts = size_split(
            0, 100, 1, K_ONE_BYTE_PER_UNIT,
            {linked_executor(nullptr), linked_executor(std::make_shared<const PerByteLink>(0.0, 0.005))});

        ASSERT_EQ(parts.size(), 2u);
        EXPECT_EQ(length_of(parts[0]), 60u);
        EXPECT_EQ(length_of(parts[1]), 40u);
    }

    /**
     * @brief Tests that a share whose transfer costs more than it computes is dropped.
     *
     * The third executor's link has a latency of 0.4 s; its equal-finish share computes in under 0.1 s,
     * so it is dropped and the other two take 50 each.
     */
    TEST(Small_SplitSizing, AShareBelowItsTransferIsDropped)
    {
        const std::vector<SizedPart> parts = size_split(
            0, 100, 1, K_ONE_BYTE_PER_UNIT,
            {linked_executor(nullptr), linked_executor(nullptr),
             linked_executor(std::make_shared<const PerByteLink>(0.4, 0.0))});

        ASSERT_EQ(parts.size(), 2u);
        EXPECT_EQ(parts[1].device, 1u);
        EXPECT_EQ(length_of(parts[0]), 50u);
        EXPECT_EQ(length_of(parts[1]), 50u);
    }
} // namespace
