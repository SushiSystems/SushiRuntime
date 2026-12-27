/**************************************************************************/
/* run_work_scope.hpp                                                     */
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
 * @file run_work_scope.hpp
 * @brief Declares RunWorkScope, which marks a thread while it executes work of a run.
 * @author Mustafa Garip
 * @see modules/engine/task/README.md
 */

#pragma once

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Marks the calling thread as executing work of a run until the scope ends, where
         *        SR_ENABLE_ASSERTIONS is 1; elsewhere it does nothing. Scopes nest.
         * @see modules/engine/task/README.md
         */
        class RunWorkScope final
        {
            public:
                /** @brief Opens the scope on the calling thread. */
                RunWorkScope() noexcept
                {
                    if constexpr (K_MARKS_THREADS)
                        ++depth();
                }

                /** @brief Closes the scope on the thread that opened it. */
                ~RunWorkScope()
                {
                    if constexpr (K_MARKS_THREADS)
                        --depth();
                }

                RunWorkScope(const RunWorkScope&) = delete;
                RunWorkScope& operator=(const RunWorkScope&) = delete;
                RunWorkScope(RunWorkScope&&) = delete;
                RunWorkScope& operator=(RunWorkScope&&) = delete;

                /** @brief Returns whether a scope is open on the calling thread. */
                [[nodiscard]] static bool is_open() noexcept { return depth() != 0; }

            private:
                /** @brief Says whether this build marks the threads. */
                static constexpr bool K_MARKS_THREADS = SR_ENABLE_ASSERTIONS != 0;

                /** @brief Returns the count of scopes open on the calling thread. */
                SUSHIRUNTIME_API static int& depth() noexcept;
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
