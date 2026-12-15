/**************************************************************************/
/* recorded_captures.cpp                                                  */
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
 * @file recorded_captures.cpp
 * @brief Implements RecordedCaptures, what each node of a recording submitted when recorded.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#include "recorded_captures.hpp"

#include <cstddef>
#include <vector>

#include <SushiRuntime/core/capture_fingerprint.hpp>
#include <SushiRuntime/task/node.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        RecordedCaptures::RecordedCaptures(const std::vector<Internal::Graph::Node*>& order) : order_(order)
        {
            retake();
        }

        bool RecordedCaptures::are_current() const
        {
            for (std::size_t position = 0; position < order_.size(); ++position)
                if (order_[position]->dispatched_capture() != captures_[position])
                    return false;
            return true;
        }

        bool RecordedCaptures::keep_kernels() const
        {
            for (std::size_t position = 0; position < order_.size(); ++position)
                if (!order_[position]->capture_fingerprint.has_same_kernel(captures_[position]))
                    return false;
            return true;
        }

        void RecordedCaptures::retake()
        {
            captures_.clear();
            captures_.reserve(order_.size());
            for (Internal::Graph::Node* node : order_)
                captures_.push_back(node->dispatched_capture());
        }

    } // namespace Execution
} // namespace SushiRuntime
