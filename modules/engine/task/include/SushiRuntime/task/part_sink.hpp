/**************************************************************************/
/* part_sink.hpp                                                          */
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
 * @file part_sink.hpp
 * @brief Declares PartSink, through which a runner of remote parts returns their end to the scheduler.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/core/error.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;

        /**
         * @brief Takes the end of each part of a split node that ran, or failed to run, on a worker.
         *
         * Each call consumes the node reference the runner took when it sent the part, so the caller does not
         * touch the node after the call. Any thread may call.
         * @see modules/engine/task/README.md
         */
        class PartSink
        {
            public:
                /**
                 * @brief Ends the share of one part whose output arrived; the share that ends last completes the
                 *        node through the remote completion whole nodes use.
                 */
                virtual void complete_part(Node& node) = 0;

                /**
                 * @brief Runs part @p part of the node on this machine instead, on the device its
                 *        split joins on; the part's share ends when that run does.
                 */
                virtual void rerun_part(Node& node, std::size_t part) = 0;

                /**
                 * @brief Records @p error as the failure of the node's run, then ends the part's
                 *        share as complete_part() does; the aborting run skips the successors.
                 */
                virtual void fail_part(Node& node, Error error) = 0;

            protected:
                /** @brief Keeps a sink from being destroyed through this interface. */
                ~PartSink() = default;
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
