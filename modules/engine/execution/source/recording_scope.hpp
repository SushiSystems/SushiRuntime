/**************************************************************************/
/* recording_scope.hpp                                                    */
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
 * @file recording_scope.hpp
 * @brief Declares RecordingScope, which records a queue into a command graph while it lives.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#pragma once

#include "sycl_graph.hpp"

#if SR_HAS_SYCL_GRAPH

#include <cstddef>

#include <sycl/sycl.hpp>

namespace SushiRuntime
{
    namespace Internal::Device
    {
        class DeviceQueueSet;
    }

    namespace Internal::Execution
    {
        /**
         * @brief Records what is submitted to a private queue into a command graph, and ends the
         *        recording on every path.
         * @see modules/engine/execution/source/chain_replay.md
         */
        class RecordingScope final
        {
            public:
                /**
                 * @brief Starts recording @p queue into @p graph and admits it to @p devices, so a
                 *        body handed it finds its device; all three outlive this object.
                 * @param device The device of @p devices the queue was built on.
                 */
                RecordingScope(ModifiableGraph& graph, sycl::queue& queue,
                               Device::DeviceQueueSet& devices, std::size_t device);

                /** @brief Ends the recording unless end() already did; a failure is logged. */
                ~RecordingScope();

                RecordingScope(const RecordingScope&) = delete;
                RecordingScope& operator=(const RecordingScope&) = delete;
                RecordingScope(RecordingScope&&) = delete;
                RecordingScope& operator=(RecordingScope&&) = delete;

                /** @brief Ends the recording; what it throws reaches the caller. */
                void end();

            private:
                ModifiableGraph& graph_;          /**< The graph recorded into. */
                sycl::queue& queue_;              /**< The private queue recorded. */
                Device::DeviceQueueSet& devices_; /**< The set the queue is admitted to. */
                bool ended_ = false;              /**< Whether end() ran. */
        };

    } // namespace Internal::Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
