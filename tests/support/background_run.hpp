/**************************************************************************/
/* background_run.hpp                                                     */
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
 * @file background_run.hpp
 * @brief Declares BackgroundRun, which runs a graph once on its own thread so a run that never returns fails a test.
 * @see tests/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <chrono>
#include <future>
#include <memory>
#include <thread>

namespace TestSupport
{

/** @brief Runs a graph once on its own thread, so a run that never returns fails a test instead of hanging it. */
class BackgroundRun final
{
    public:
        /** @brief Starts the run of a graph of any kind with a run() that returns a Result; graph outlives this object. */
        template <class Runnable>
        explicit BackgroundRun(Runnable& graph)
        {
            auto done = std::make_shared<std::promise<bool>>();
            finished_ = done->get_future().share();
            thread_ = std::thread([&graph, done] { done->set_value(graph.run().has_value()); });
        }

        /** @brief Joins a run that returned and detaches one that did not. */
        ~BackgroundRun()
        {
            if (!thread_.joinable())
                return;
            if (finished_.wait_for(std::chrono::seconds(0)) == std::future_status::ready)
                thread_.join();
            else
                thread_.detach();
        }

        BackgroundRun(const BackgroundRun&) = delete;
        BackgroundRun& operator=(const BackgroundRun&) = delete;
        BackgroundRun(BackgroundRun&&) = delete;
        BackgroundRun& operator=(BackgroundRun&&) = delete;

        /** @brief Returns whether the run returned within limit, and joins it if so. */
        template <class Rep, class Period>
        [[nodiscard]] bool wait(std::chrono::duration<Rep, Period> limit)
        {
            if (finished_.wait_for(limit) != std::future_status::ready)
                return false;
            if (thread_.joinable())
                thread_.join();
            return true;
        }

        /** @brief Returns whether the run returned within limit and succeeded. */
        template <class Rep, class Period>
        [[nodiscard]] bool succeeded(std::chrono::duration<Rep, Period> limit)
        {
            return wait(limit) && finished_.get();
        }

    private:
        /// @brief Becomes ready with the run's success when run() returned.
        std::shared_future<bool> finished_;

        /// @brief The thread that calls run().
        std::thread thread_;
};

} // namespace TestSupport
