/**************************************************************************/
/* test_transport_lifecycle.cpp                                           */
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
 * @file test_transport_lifecycle.cpp
 * @brief Tests TransportLifecycle: one start, one stop, and the state each leaves.
 * @see tests/extension/transport/README.md
 * @author Mustafa Garip
 */

#include <string>

#include <gtest/gtest.h>

#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/transport/transport_lifecycle.hpp>

using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Counts the openings and closings of one lifecycle under test. */
    class Small_TransportLifecycle : public ::testing::Test
    {
        protected:
            /** @brief Starts with an opening that returns @p status and the text "opened". */
            TransportResult start(TransportStatus status = TransportStatus::Ok)
            {
                return lifecycle_.start([&]
                {
                    ++openings_;
                    ran_during_opening_ = lifecycle_.is_running();
                    return TransportResult{status, "opened"};
                });
            }

            /** @brief Stops with a closing that is counted. */
            void stop()
            {
                lifecycle_.stop([&]
                {
                    ++closings_;
                    ran_during_closing_ = lifecycle_.is_running();
                });
            }

            /// @brief The lifecycle under test.
            TransportLifecycle lifecycle_{"the test transport"};

            /// @brief How many times the opening ran.
            int openings_ = 0;

            /// @brief How many times the closing ran.
            int closings_ = 0;

            /// @brief What is_running() returned inside the last opening.
            bool ran_during_opening_ = false;

            /// @brief What is_running() returned inside the last closing.
            bool ran_during_closing_ = true;
    };

    /** @brief Tests that a start returns what the opening returned, with its text. */
    TEST_F(Small_TransportLifecycle, StartReturnsWhatTheOpeningReturned)
    {
        const TransportResult result = start();

        EXPECT_EQ(result.status, TransportStatus::Ok);
        EXPECT_EQ(result.message, "opened");
        EXPECT_EQ(openings_, 1);
    }

    /** @brief Tests that frames are taken from before the opening until before the closing. */
    TEST_F(Small_TransportLifecycle, RunsFromBeforeTheOpeningUntilBeforeTheClosing)
    {
        EXPECT_FALSE(lifecycle_.is_running());

        EXPECT_TRUE(start().is_ok());
        EXPECT_TRUE(ran_during_opening_);
        EXPECT_TRUE(lifecycle_.is_running());

        stop();
        EXPECT_FALSE(ran_during_closing_);
        EXPECT_FALSE(lifecycle_.is_running());
    }

    /** @brief Tests that a second start opens nothing, names the transport and leaves it running. */
    TEST_F(Small_TransportLifecycle, ASecondStartIsRefused)
    {
        ASSERT_TRUE(start().is_ok());

        const TransportResult second = start();

        EXPECT_EQ(second.status, TransportStatus::AlreadyStarted);
        EXPECT_EQ(second.message,
                  "the test transport was started before; a transport starts once");
        EXPECT_EQ(openings_, 1);
        EXPECT_TRUE(lifecycle_.is_running());
    }

    /** @brief Tests that an opening that was refused leaves nothing to close or to start again. */
    TEST_F(Small_TransportLifecycle, ARefusedOpeningLeavesNothingToClose)
    {
        EXPECT_EQ(start(TransportStatus::BindFailed).status, TransportStatus::BindFailed);
        EXPECT_FALSE(lifecycle_.is_running());

        stop();
        EXPECT_EQ(closings_, 0);
        EXPECT_EQ(start().status, TransportStatus::AlreadyStarted);
        EXPECT_EQ(openings_, 1);
    }

    /** @brief Tests that the closing runs at the first stop only. */
    TEST_F(Small_TransportLifecycle, StopClosesOnce)
    {
        ASSERT_TRUE(start().is_ok());

        stop();
        stop();

        EXPECT_EQ(closings_, 1);
    }

    /** @brief Tests that a stop before the start closes nothing and that no start follows it. */
    TEST_F(Small_TransportLifecycle, NoStartFollowsAStop)
    {
        stop();

        const TransportResult result = start();

        EXPECT_EQ(closings_, 0);
        EXPECT_EQ(openings_, 0);
        EXPECT_EQ(result.status, TransportStatus::Failed);
        EXPECT_EQ(result.message, "the test transport was stopped before it was started");
    }
} // namespace
