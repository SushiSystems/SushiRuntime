/**************************************************************************/
/* part_end.hpp                                                           */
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
 * @file part_end.hpp
 * @brief Declares PartEnd, where a task that runs one part of a split node returns, and PartReturn.
 * @author Mustafa Garip
 * @see modules/extension/pending_tasks/README.md
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/core/error.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Distributed
    {
        /**
         * @brief Takes the end of a task that ran, or failed to run, one part of a split node on a worker.
         *
         * Whoever receives a PendingTask with a part calls exactly one of the three, once; the call
         * consumes the node reference the task held. Any thread may call.
         */
        class PartEnd
        {
            public:
                /** @brief Ends the part whose outputs arrived whole. */
                virtual void complete(Internal::Graph::Node& node) = 0;

                /** @brief Runs part @p part of the node on this machine instead. */
                virtual void rerun(Internal::Graph::Node& node, std::size_t part) = 0;

                /** @brief Ends the node's run with @p error; the part does not run again. */
                virtual void fail(Internal::Graph::Node& node, Error error) = 0;

            protected:
                /** @brief Keeps an end from being destroyed through this interface. */
                ~PartEnd() = default;
        };

        /** @brief Names the part of a split node a task runs and where its end goes. */
        struct PartReturn
        {
            PartEnd* end = nullptr; /**< Takes the part's end; outlives the task. */
            std::size_t index = 0;  /**< The part's index among the node's placed parts. */
        };
    } // namespace Distributed
} // namespace SushiRuntime
