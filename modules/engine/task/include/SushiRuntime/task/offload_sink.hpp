/**************************************************************************/
/* offload_sink.hpp                                                       */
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
 * @file offload_sink.hpp
 * @brief Declares OffloadSink, through which a coordinator returns nodes to the scheduler.
 * @author Mustafa Garip
 * @see modules/engine/task/README.md
 */

#pragma once

#include <SushiRuntime/core/error.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;

        /**
         * @brief Takes back the nodes an offload coordinator accepted at dispatch.
         *
         * complete_remote() runs on a coordinator thread; resubmit() and fail() also on a pool
         * worker that offers a node or runs a part. Several threads may call at once; each consumes
         * the reference try_offload() handed over, so the caller touches the node before the call.
         * @see modules/engine/task/README.md
         */
        class OffloadSink
        {
            public:
                /**
                 * @brief Queues a node that no worker finished for another dispatch.
                 *
                 * The implementer takes its own scheduling reference, releases the caller's
                 * and returns without waiting for the node to run. The node may be offered
                 * to try_offload() again.
                 * @param node Accepted by try_offload() and not yet returned through this sink.
                 */
                virtual void resubmit(Node& node) = 0;

                /**
                 * @brief Completes a node a worker ran, as the poller does for a local one.
                 *
                 * The implementer satisfies one dependency on every successor, queues those
                 * that became ready, and releases the caller's reference. It may take a
                 * queue lock; it does not wait for a successor to run.
                 * @param node Accepted by try_offload(); its outputs are already in place.
                 */
                virtual void complete_remote(Node& node) = 0;

                /**
                 * @brief Ends the node's run with an error and completes the node unrun.
                 *
                 * The implementer records @p error as the run's failure, the way a task that
                 * throws does, releases the node's successors, which the aborting run skips,
                 * and releases the caller's reference.
                 * @param node Accepted by try_offload() and not yet returned through this sink.
                 */
                virtual void fail(Node& node, Error error) = 0;

            protected:
                /** @brief Keeps a sink from being destroyed through this interface. */
                ~OffloadSink() = default;
        };

    } // namespace Graph
} // namespace SushiRuntime
