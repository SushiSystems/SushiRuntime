/**************************************************************************/
/* replay_payback.hpp                                                     */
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
 * @file replay_payback.hpp
 * @brief Declares ReplayPayback, which tells when recording a plan costs more than replaying saves.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Weighs the time spent recording a plan against the time its replays saved, one
         *        account per recording, from its first submission to the reuse that made it stale.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class ReplayPayback final
        {
            public:
                /**
                 * @brief Accounts in a row that may close unpaid before the plan stops replaying.
                 */
                static constexpr std::size_t K_UNPAID_ACCOUNTS = 4;

                /** @brief Adds the time one recording, or one refresh of it, took. */
                void add_recording(std::uint64_t took_ns) noexcept
                {
                    spent_ns_ += took_ns;
                }

                /** @brief Adds @p steps replayed steps. */
                void add_steps(std::size_t steps) noexcept
                {
                    steps_ += steps;
                }

                /**
                 * @brief Closes the account and opens an empty one.
                 * @param saved_step_ns What one replayed step saves over one submitted node by
                 *        node.
                 * @return Whether K_UNPAID_ACCOUNTS in a row saved less than they cost.
                 */
                [[nodiscard]] bool close(double saved_step_ns) noexcept
                {
                    const double saved_ns = static_cast<double>(steps_) * saved_step_ns;
                    unpaid_ = saved_ns < static_cast<double>(spent_ns_) ? unpaid_ + 1 : 0;
                    spent_ns_ = 0;
                    steps_ = 0;
                    return unpaid_ >= K_UNPAID_ACCOUNTS;
                }

            private:
                std::uint64_t spent_ns_ = 0; /**< Time spent recording in this account. */
                std::size_t steps_ = 0;      /**< Steps replayed in this account. */
                std::size_t unpaid_ = 0;     /**< Accounts closed unpaid since the last one paid. */
        };

    } // namespace Internal::Graph
} // namespace SushiRuntime
