/**************************************************************************/
/* idle_pause_contract.hpp                                                */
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
 * @file idle_pause_contract.hpp
 * @brief Declares IdlePauseContract, the cases every IdlePause adapter passes, and PausedWorker.
 * @see tests/engine/scheduler/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <chrono>
#include <future>
#include <memory>

#include <gtest/gtest.h>

#include <SushiRuntime/scheduler/idle_pause.hpp>

namespace TestSupport
{
    /**
     * @brief Runs a thread that enters a pause and finds no work.
     *
     * The constructor returns once the thread was told so, which is when a wake must end its pause.
     */
    class PausedWorker
    {
        public:
            /** @brief Starts the thread in @p pause, which must outlive it. */
            explicit PausedWorker(SushiRuntime::Internal::Scheduler::IdlePause& pause)
                : pause_(pause), left_(std::async(std::launch::async, [this] { enter(); }))
            {
                told_.get_future().wait();
            }

            PausedWorker(const PausedWorker&) = delete;
            PausedWorker& operator=(const PausedWorker&) = delete;

            /** @brief Ends the pause, so the thread can be joined. */
            ~PausedWorker() { pause_.wake_all(); }

            /** @brief Returns whether the pause ended within 5 s. */
            [[nodiscard]] bool left() const
            {
                return left_.wait_for(std::chrono::seconds(5)) == std::future_status::ready;
            }

        private:
            /** @brief Pauses once and tells the constructor when it was asked for work. */
            void enter()
            {
                pause_.enter([this] { told_.set_value(); return false; });
            }

            /** @brief The pause under test. */
            SushiRuntime::Internal::Scheduler::IdlePause& pause_;
            /** @brief Fulfilled when the thread was told of no work. */
            std::promise<void> told_;
            /** @brief Ready once the thread left the pause; declared last, so joined first. */
            std::future<void> left_;
    };

    /**
     * @brief Fixture of the pause contract.
     * @tparam Maker A type with a static make() returning std::unique_ptr<IdlePause>, a pause whose
     *         own time does not end within a test.
     */
    template <class Maker>
    class IdlePauseContract : public ::testing::Test
    {
        protected:
            /** @brief Makes the adapter each case runs on. */
            void SetUp() override { pause_ = Maker::make(); }

            /** @brief Returns the adapter under test. */
            [[nodiscard]] SushiRuntime::Internal::Scheduler::IdlePause& pause() { return *pause_; }

        private:
            /** @brief The adapter under test, one per case. */
            std::unique_ptr<SushiRuntime::Internal::Scheduler::IdlePause> pause_;
    };

    TYPED_TEST_SUITE_P(IdlePauseContract);

    /** @brief Tests that a worker with work is asked once and does not pause. */
    TYPED_TEST_P(IdlePauseContract, AWorkerWithWorkDoesNotPause)
    {
        int asked = 0;

        this->pause().enter([&asked] { ++asked; return true; });

        EXPECT_EQ(asked, 1);
    }

    /** @brief Tests that a wake ends the pause of a worker that was just told of no work. */
    TYPED_TEST_P(IdlePauseContract, AWakeEndsAPause)
    {
        const PausedWorker worker(this->pause());

        this->pause().wake_one();

        EXPECT_TRUE(worker.left());
    }

    /** @brief Tests that waking all ends the pause of each of two workers. */
    TYPED_TEST_P(IdlePauseContract, WakingAllEndsEveryPause)
    {
        const PausedWorker first(this->pause());
        const PausedWorker second(this->pause());

        this->pause().wake_all();

        EXPECT_TRUE(first.left());
        EXPECT_TRUE(second.left());
    }

    REGISTER_TYPED_TEST_SUITE_P(IdlePauseContract, AWorkerWithWorkDoesNotPause, AWakeEndsAPause,
                                WakingAllEndsEveryPause);
} // namespace TestSupport
