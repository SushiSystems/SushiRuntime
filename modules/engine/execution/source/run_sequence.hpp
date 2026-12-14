/**************************************************************************/
/* run_sequence.hpp                                                       */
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
 * @file run_sequence.hpp
 * @brief Defines RunSequence, the position of an engine inside the steps of a submitted sequence.
 * @author Mustafa Garip
 * @see modules/engine/execution/README.md
 */

#pragma once

#include <cstddef>
#include <vector>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Walks the steps of a sequence in list order, one step at a time.
         * @see modules/engine/execution/README.md
         */
        class RunSequence final
        {
            public:
                /**
                 * @brief Returns why a list cannot run as a sequence, or nothing when it can.
                 * @return InvalidGraph for an empty list, an entry of no step or a plan with no root.
                 */
                [[nodiscard]] static Result<void> check(const std::vector<SequenceEntry>& entries)
                {
                    if (entries.empty())
                        return make_error(Error{ErrorCode::InvalidGraph,
                                                "submit_sequence(): the list names no plan."});
                    for (const SequenceEntry& entry : entries)
                    {
                        if (entry.steps == 0)
                            return make_error(Error{ErrorCode::InvalidGraph,
                                                    "submit_sequence(): an entry runs no step; "
                                                    "give every entry at least one."});
                        if (entry.graph.roots.empty())
                            return make_error(Error{ErrorCode::InvalidGraph,
                                                    "Received a compiled graph with no root nodes."});
                    }
                    return {};
                }

                /**
                 * @brief Copies the list and stands on the first step of its first entry.
                 * @pre check() accepted @p entries.
                 */
                void begin(const std::vector<SequenceEntry>& entries)
                {
                    entries_.clear();
                    for (const SequenceEntry& entry : entries)
                        entries_.push_back(entry);
                    entry_ = 0;
                    step_ = 0;
                }

                /** @brief Returns whether a sequence is being walked. */
                [[nodiscard]] bool active() const noexcept { return !entries_.empty(); }

                /**
                 * @brief Returns the plan of the step the sequence stands on.
                 * @pre active() is true.
                 */
                [[nodiscard]] Internal::Graph::CompiledGraph& graph() const noexcept
                {
                    return entries_[entry_].graph;
                }

                /**
                 * @brief Readies the plan for the step the sequence stands on: calls the entry's
                 *        prelude, or rearms the plan when the entry has none.
                 * @pre active() is true and no step of the plan is running.
                 */
                void prepare_step() const
                {
                    const SequenceEntry& entry = entries_[entry_];
                    if (entry.prelude.call != nullptr)
                        entry.prelude.call(entry.prelude.owner, step_);
                    else
                        entry.graph.rearm();
                }

                /**
                 * @brief Moves to the next step.
                 * @return False, standing where it was, when the step stood on was the last.
                 * @pre active() is true.
                 */
                [[nodiscard]] bool advance() noexcept
                {
                    if (step_ + 1 < entries_[entry_].steps)
                    {
                        ++step_;
                        return true;
                    }
                    if (entry_ + 1 < entries_.size())
                    {
                        ++entry_;
                        step_ = 0;
                        return true;
                    }
                    return false;
                }

                /** @brief Ends the walk; the list keeps its capacity for the next one. */
                void clear() noexcept { entries_.clear(); }

            private:
                std::vector<SequenceEntry> entries_; /**< The list being walked; empty when none. */
                std::size_t entry_ = 0;              /**< The entry stood on. */
                std::size_t step_ = 0;               /**< The step of that entry stood on. */
        };
    } // namespace Internal::Execution
} // namespace SushiRuntime
