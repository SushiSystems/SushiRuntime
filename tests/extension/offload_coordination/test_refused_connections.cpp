/**************************************************************************/
/* test_refused_connections.cpp                                           */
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
 * @file test_refused_connections.cpp
 * @brief Tests RefusedConnections: what it counts and how it spaces its lines.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>

#include <gtest/gtest.h>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/offload_coordination/refused_connections.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Holds the time between two lines of one cause, in nanoseconds. */
    constexpr std::uint64_t K_SPACING_NS = 10'000'000'000ull;

    /** @brief Records refusals at the times a test sets. */
    class Small_RefusedConnections : public ::testing::Test
    {
        protected:
            /** @brief Records one refusal of the given cause. */
            void refuse(PeerRefusalCause cause)
            {
                PeerRefusal refusal;
                refusal.cause = cause;
                refusal.endpoint = "10.0.0.9:50000";
                refused_.record(refusal);
            }

            /** @brief Returns the warnings logged since the test began. */
            std::size_t warnings() const
            {
                return log_.count_at(SushiLog::LogLevel::Warn);
            }

            /// @brief Holds the lines the unit writes.
            const TestRunner::LogCapture log_;

            /// @brief Moves only when the test says.
            ManualClock clock_{K_SPACING_NS};

            /// @brief The unit under test.
            RefusedConnections refused_{clock_};
    };
} // namespace

/** @brief Tests that a wrong secret and another version are counted apart from the rest. */
TEST_F(Small_RefusedConnections, AWrongSecretAndAnotherVersionAreCountedApart)
{
    refuse(PeerRefusalCause::WrongProof);
    refuse(PeerRefusalCause::WrongProof);
    refuse(PeerRefusalCause::VersionMismatch);
    refuse(PeerRefusalCause::TimedOut);

    EXPECT_EQ(refused_.statistics().wrong_proof, 2u);
    EXPECT_EQ(refused_.statistics().other_version, 1u);
}

/** @brief Tests that the line of a refusal names the address, the cause and the detail. */
TEST_F(Small_RefusedConnections, ALineNamesTheAddressTheCauseAndTheDetail)
{
    PeerRefusal refusal;
    refusal.cause = PeerRefusalCause::VersionMismatch;
    refusal.endpoint = "10.0.0.9:50000";
    refusal.text = "protocol v6, this build speaks v7";

    refused_.record(refusal);

    EXPECT_TRUE(log_.has_message(SushiLog::LogLevel::Warn, "10.0.0.9:50000"));
    EXPECT_TRUE(log_.has_message(SushiLog::LogLevel::Warn, "protocol v6, this build speaks v7"));
}

/** @brief Tests that a flood of one cause writes one line in ten seconds and says how many. */
TEST_F(Small_RefusedConnections, AFloodOfOneCauseWritesOneLineInTenSeconds)
{
    refuse(PeerRefusalCause::TimedOut);
    refuse(PeerRefusalCause::TimedOut);
    clock_.advance(K_SPACING_NS - 1);
    refuse(PeerRefusalCause::TimedOut);
    ASSERT_EQ(warnings(), 1u);

    clock_.advance(1);
    refuse(PeerRefusalCause::TimedOut);

    EXPECT_EQ(warnings(), 2u);
    EXPECT_TRUE(log_.has_message(SushiLog::LogLevel::Warn, "2 more of this cause"));
}

/** @brief Tests that a flood of one cause does not hide the line of another. */
TEST_F(Small_RefusedConnections, AFloodOfOneCauseLeavesTheLineOfAnother)
{
    refuse(PeerRefusalCause::TimedOut);
    refuse(PeerRefusalCause::TimedOut);

    refuse(PeerRefusalCause::WrongProof);

    EXPECT_EQ(warnings(), 2u);
}
