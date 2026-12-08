/**************************************************************************/
/* part_transfer_table.cpp                                                */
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
 * @file part_transfer_table.cpp
 * @brief Defines PartTransferTable.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include "part_transfer_table.hpp"

#include <algorithm>
#include <utility>

#include <SushiRuntime/buffer_exchange/buffer_exchange.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns whether [offset, offset + length) lies inside one run of @p runs. */
            [[nodiscard]] bool inside_runs(const ByteRuns& runs, std::uint64_t offset, std::uint64_t length) noexcept
            {
                if (runs.run_count == 0 || length == 0 || offset < runs.start)
                    return false;
                const std::uint64_t from_start = offset - runs.start;
                const std::uint64_t run =
                    runs.run_count == 1 || runs.run_stride == 0 ? 0 : from_start / runs.run_stride;
                if (run >= runs.run_count)
                    return false;
                const std::uint64_t within = from_start - run * runs.run_stride;
                return within < runs.run_length && length <= runs.run_length - within;
            }
        } // namespace

        void PartTransferTable::declare(std::uint64_t task_id, std::size_t device, span<const BufferHandle> inputs,
                                        span<const BufferHandle> outputs, span<const ByteRuns> runs)
        {
            Part part;
            part.device = device;
            part.inputs.assign(inputs.begin(), inputs.end());
            part.outputs.reserve(outputs.size());
            for (std::size_t index = 0; index < outputs.size() && index < runs.size(); ++index)
                part.outputs.push_back(Output{outputs[index], runs[index], 0, 0});
            parts_[task_id] = std::move(part);
        }

        bool PartTransferTable::is_part(std::uint64_t task_id) const noexcept
        {
            return parts_.find(task_id) != parts_.end();
        }

        std::optional<std::size_t> PartTransferTable::device_of(std::uint64_t task_id) const noexcept
        {
            const auto part = parts_.find(task_id);
            if (part == parts_.end())
                return std::nullopt;
            return part->second.device;
        }

        std::optional<std::size_t> PartTransferTable::input_device(GlobalHandle id,
                                                                   std::uint32_t version) const noexcept
        {
            for (const auto& entry : parts_)
            {
                for (const BufferHandle& input : entry.second.inputs)
                {
                    if (input.id == id && input.version == version)
                        return entry.second.device;
                }
            }
            return std::nullopt;
        }

        ChunkStatus PartTransferTable::advance(const Step& step)
        {
            const auto part = parts_.find(step.task_id);
            if (part == parts_.end())
                return ChunkStatus::Malformed;
            std::vector<Output>& outputs = part->second.outputs;
            const auto output = std::find_if(outputs.begin(), outputs.end(),
                                             [&step](const Output& candidate) { return candidate.handle.id == step.id; });
            if (output == outputs.end() || output->handle.size_bytes != step.size_bytes ||
                !inside_runs(output->runs, step.offset, step.length))
                return ChunkStatus::Malformed;

            const bool in_order = output->run < output->runs.run_count &&
                                  step.offset == output->runs.run_start(output->run) + output->in_run;
            if (!in_order)
            {
                output->run = 0;
                output->in_run = 0;
                return ChunkStatus::Gap;
            }
            output->in_run += step.length;
            if (output->in_run == output->runs.run_length)
            {
                output->in_run = 0;
                ++output->run;
            }
            const bool complete = output->run == output->runs.run_count;
            if (step.last != complete)
                return ChunkStatus::Malformed;
            return complete ? ChunkStatus::Completed : ChunkStatus::Applied;
        }

        bool PartTransferTable::take(std::uint64_t task_id) noexcept
        {
            const auto part = parts_.find(task_id);
            if (part == parts_.end())
                return false;
            const bool whole = std::all_of(part->second.outputs.begin(), part->second.outputs.end(),
                                           [](const Output& output) { return output.run == output.runs.run_count; });
            parts_.erase(part);
            return whole;
        }

        void PartTransferTable::forget(std::uint64_t task_id) noexcept
        {
            parts_.erase(task_id);
        }
    } // namespace Distributed
} // namespace SushiRuntime
