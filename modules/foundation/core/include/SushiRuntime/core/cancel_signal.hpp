/**************************************************************************/
/* cancel_signal.hpp                                                      */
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
 * @file cancel_signal.hpp
 * @brief Declares CancelSignal, whether a run was cancelled, set from any thread.
 * @author Mustafa Garip
 * @see modules/foundation/core/README.md
 */

#pragma once

#include <atomic>

namespace SushiRuntime
{
    namespace Detail
    {
        /**
         * @brief Holds whether a run was cancelled; any thread sets it, and a reader pays one
         *        atomic load.
         * @see modules/foundation/core/README.md
         */
        class CancelSignal final
        {
            public:
                /** @brief Marks the run cancelled; any thread may call it. */
                void cancel() noexcept
                {
                    cancelled_.store(true, std::memory_order_release);
                }

                /** @brief Tells whether cancel() was called and not yet cleared. */
                [[nodiscard]] bool is_cancelled() const noexcept
                {
                    return cancelled_.load(std::memory_order_acquire);
                }

                /** @brief Clears the signal at the start of a fresh run. */
                void clear() noexcept
                {
                    cancelled_.store(false, std::memory_order_release);
                }

            private:
                /** @brief Whether cancel() was called since the last clear(). */
                std::atomic<bool> cancelled_{false};
        };
    } // namespace Detail
} // namespace SushiRuntime
