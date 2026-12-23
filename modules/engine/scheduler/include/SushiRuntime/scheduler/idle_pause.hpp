/**************************************************************************/
/* idle_pause.hpp                                                         */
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
 * @file idle_pause.hpp
 * @brief Declares IdlePause, the wait of a worker that finds no work during a run.
 * @author Mustafa Garip
 * @see modules/engine/scheduler/README.md
 */

#pragma once

#include <functional>

namespace SushiRuntime
{
    namespace Internal::Scheduler
    {
        /**
         * @brief Holds back a worker that finds no work during a run, until woken or its time ends.
         *
         * The pool pauses on a TimedIdlePause; a test passes a ManualIdlePause to see the pauses.
         * @see modules/engine/scheduler/README.md
         */
        class IdlePause
        {
            public:
                virtual ~IdlePause() = default;

                /**
                 * @brief Blocks the calling worker until a wake or the end of the pause's time.
                 * @param has_work Asked once, before the worker blocks; true returns at once, and
                 *        a wake that follows the answer ends the pause.
                 */
                virtual void enter(const std::function<bool()>& has_work) = 0;

                /**
                 * @brief Ends the pause of one worker, or of none when no worker pauses.
                 * @pre has_work already answers true for what the worker is woken for.
                 */
                virtual void wake_one() noexcept = 0;

                /** @brief Ends the pause of every worker. */
                virtual void wake_all() noexcept = 0;

            protected:
                IdlePause() = default;
                IdlePause(const IdlePause&) = default;
                IdlePause& operator=(const IdlePause&) = default;
        };
    } // namespace Internal::Scheduler
} // namespace SushiRuntime
