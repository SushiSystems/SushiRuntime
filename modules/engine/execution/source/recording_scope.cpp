/**************************************************************************/
/* recording_scope.cpp                                                    */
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
 * @file recording_scope.cpp
 * @brief Implements RecordingScope, which records a private queue into a command graph.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#include "recording_scope.hpp"

#if SR_HAS_SYCL_GRAPH

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
#include <SushiRuntime/execution/execution_log_category.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        RecordingScope::RecordingScope(ModifiableGraph& graph, sycl::queue& queue,
                                       Device::DeviceQueueSet& devices, std::size_t device)
            : graph_(graph), queue_(queue), devices_(devices)
        {
            graph_.begin_recording(queue_);
            devices_.admit(queue_, device);
        }

        RecordingScope::~RecordingScope()
        {
            devices_.dismiss(queue_);
            if (ended_)
                return;
            const Result<void> ended = SYCL::translate_exceptions(
                [this]()
                {
                    graph_.end_recording(queue_);
                });
            if (!ended)
                SR_LOG_WARN(K_EXECUTION_LOG_CATEGORY,
                            "Ending a failed recording threw: {}; its private queue is dropped.",
                            ended.error().message);
        }

        void RecordingScope::end()
        {
            ended_ = true;
            graph_.end_recording(queue_);
        }

    } // namespace Internal::Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
