/**************************************************************************/
/* test_departure_words.cpp                                               */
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
 * @file test_departure_words.cpp
 * @brief Tests the words of a log line: no two causes and no two reasons share theirs.
 * @see tests/extension/wire/README.md
 * @author Mustafa Garip
 */

#include <set>
#include <string>

#include <gtest/gtest.h>

#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/wire/departure_words.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

using namespace SushiRuntime::Distributed;

/** @brief Tests that a log line tells every cause of a loss apart. */
TEST(Small_DepartureWords, EveryCauseOfALossHasWordsOfItsOwn)
{
    const std::set<std::string> words{
        Wire::loss_cause_words(PeerLossCause::ClosedByPeer),
        Wire::loss_cause_words(PeerLossCause::ClosedLocally),
        Wire::loss_cause_words(PeerLossCause::IOFailed),
        Wire::loss_cause_words(PeerLossCause::WriteStalled),
        Wire::loss_cause_words(PeerLossCause::MalformedFrame),
        Wire::loss_cause_words(PeerLossCause::BadSeal),
        Wire::loss_cause_words(PeerLossCause::HandlerFailed)};

    EXPECT_EQ(words.size(), 7u);
    EXPECT_EQ(words.count("unknown cause"), 0u);
}

/** @brief Tests that a log line tells every cause of a refused connection apart. */
TEST(Small_DepartureWords, EveryCauseOfARefusalHasWordsOfItsOwn)
{
    const std::set<std::string> words{
        Wire::refusal_cause_words(PeerRefusalCause::WrongProof),
        Wire::refusal_cause_words(PeerRefusalCause::VersionMismatch),
        Wire::refusal_cause_words(PeerRefusalCause::NotAHandshake),
        Wire::refusal_cause_words(PeerRefusalCause::TimedOut),
        Wire::refusal_cause_words(PeerRefusalCause::PlaceTaken),
        Wire::refusal_cause_words(PeerRefusalCause::Busy),
        Wire::refusal_cause_words(PeerRefusalCause::ConnectionEnded),
        Wire::refusal_cause_words(PeerRefusalCause::NoKey)};

    EXPECT_EQ(words.size(), 8u);
    EXPECT_EQ(words.count("unknown cause"), 0u);
}

/** @brief Tests that a log line tells every reason of a REJECT apart. */
TEST(Small_DepartureWords, EveryReasonOfARejectHasWordsOfItsOwn)
{
    const std::set<std::string> words{
        Wire::reject_reason_words(Wire::RejectReason::Version),
        Wire::reject_reason_words(Wire::RejectReason::Authentication),
        Wire::reject_reason_words(Wire::RejectReason::Malformed),
        Wire::reject_reason_words(Wire::RejectReason::Busy)};

    EXPECT_EQ(words.size(), 4u);
    EXPECT_EQ(words.count("unknown reason"), 0u);
}

/** @brief Tests that a log line tells every reason of a GOODBYE apart. */
TEST(Small_DepartureWords, EveryReasonOfAGoodbyeHasWordsOfItsOwn)
{
    const std::set<std::string> words{Wire::goodbye_reason_words(Wire::GoodbyeReason::Shutdown),
                                      Wire::goodbye_reason_words(Wire::GoodbyeReason::Liveness),
                                      Wire::goodbye_reason_words(Wire::GoodbyeReason::Detach)};

    EXPECT_EQ(words.size(), 3u);
    EXPECT_EQ(words.count("unknown reason"), 0u);
}

/** @brief Tests that the words of a GOODBYE name its reason and end on its text, if it has one. */
TEST(Small_DepartureWords, AGoodbyeNamesItsReasonAndItsText)
{
    Wire::GoodbyeMessage goodbye;
    goodbye.reason = Wire::GoodbyeReason::Detach;
    EXPECT_EQ(Wire::goodbye_words(goodbye), "said GOODBYE (detach)");

    goodbye.text = "the run ended";
    EXPECT_EQ(Wire::goodbye_words(goodbye), "said GOODBYE (detach): the run ended");
}
