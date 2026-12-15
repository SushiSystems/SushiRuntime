/**************************************************************************/
/* recorded_captures.hpp                                                  */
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
 * @file recorded_captures.hpp
 * @brief Declares RecordedCaptures, what each node of a recording submitted when it was recorded.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <vector>

#include <SushiRuntime/core/capture_fingerprint.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Internal::Execution
    {
        /**
         * @brief Holds the nodes of a recording and the capture each dispatched when it was
         *        recorded, so a reuse can tell whether the recording still holds their work.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class RecordedCaptures final
        {
            public:
                /** @brief Takes the capture each node of @p order dispatches now. */
                explicit RecordedCaptures(const std::vector<Internal::Graph::Node*>& order);

                /** @brief Returns the recording's nodes, in the plan's order. */
                [[nodiscard]] const std::vector<Internal::Graph::Node*>& order() const noexcept
                {
                    return order_;
                }

                /** @brief Returns whether every node dispatches a capture equal to its recorded one. */
                [[nodiscard]] bool are_current() const;

                /** @brief Returns whether every node still submits the kernel it was recorded with. */
                [[nodiscard]] bool keep_kernels() const;

                /** @brief Takes each node's capture again, once the recording holds their new work. */
                void retake();

            private:
                std::vector<Internal::Graph::Node*> order_;        /**< The recorded nodes, in the plan's order. */
                std::vector<Detail::CaptureFingerprint> captures_; /**< Each node's capture when recorded. */
        };

    } // namespace Execution
} // namespace SushiRuntime
