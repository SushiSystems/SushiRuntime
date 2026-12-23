/**************************************************************************/
/* dispatch_transfers.hpp                                                 */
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
 * @file dispatch_transfers.hpp
 * @brief Declares transfers_of(), the bytes a TASK_DISPATCH makes this machine and its worker move.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstddef>

#include <SushiRuntime/buffer_exchange/task_transfers.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Returns the bytes a dispatch moves: every input, and of each output the whole
         *        buffer or, for a part, the runs the part writes.
         * @param device The device of this machine the task stands in for.
         */
        [[nodiscard]] inline TaskTransfers transfers_of(const Wire::TaskDispatchMessage& message,
                                                        PeerID worker, std::size_t device)
        {
            TaskTransfers transfers;
            transfers.worker = worker;
            transfers.device = device;
            transfers.inputs = message.inputs;
            transfers.outputs.reserve(message.outputs.size());
            for (std::size_t index = 0; index < message.outputs.size(); ++index)
            {
                const BufferHandle& output = message.outputs[index];
                transfers.outputs.push_back(
                    TaskOutput{output, message.runs_whole() ? whole_buffer(output)
                                                            : message.part_outputs[index].runs});
            }
            return transfers;
        }
    } // namespace Distributed
} // namespace SushiRuntime
