/**************************************************************************/
/* current_handles.cpp                                                    */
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
 * @file current_handles.cpp
 * @brief Defines CurrentHandles.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/current_handles.hpp>

#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

#include <SushiRuntime/offload_coordination/offload_handles.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        bool CurrentHandles::read(const SharedBuffers& buffers,
                                  const Internal::Graph::OffloadState& state)
        {
            const bool is_double_buffered = state.live_reads || state.live_writes;
            if (is_double_buffered ? read_live(buffers, state) : read_kept(buffers, state))
                return true;

            handles_.clear();
            input_count_ = 0;
            return false;
        }

        bool CurrentHandles::read_live(const SharedBuffers& buffers,
                                       const Internal::Graph::OffloadState& state)
        {
            listed_.clear();
            if (state.live_reads)
                listed_.insert(listed_.end(), state.live_reads->begin(), state.live_reads->end());
            input_count_ = listed_.size();
            if (state.live_writes)
                listed_.insert(listed_.end(), state.live_writes->begin(),
                               state.live_writes->end());
            return buffers.resolve(
                SushiRuntime::span<const GlobalHandle>(listed_.data(), listed_.size()), handles_);
        }

        bool CurrentHandles::read_kept(const SharedBuffers& buffers,
                                       const Internal::Graph::OffloadState& state)
        {
            const auto* const kept = static_cast<const OffloadHandles*>(state.payload.get());
            if (kept == nullptr)
                return false;

            handles_.assign(kept->handles.begin(), kept->handles.end());
            input_count_ = kept->input_count;
            return buffers.refresh(
                SushiRuntime::span<BufferHandle>(handles_.data(), handles_.size()));
        }

        SushiRuntime::span<const BufferHandle> CurrentHandles::inputs() const noexcept
        {
            return SushiRuntime::span<const BufferHandle>(handles_.data(), input_count_);
        }

        SushiRuntime::span<BufferHandle> CurrentHandles::outputs() noexcept
        {
            return SushiRuntime::span<BufferHandle>(handles_.data() + input_count_,
                                                    handles_.size() - input_count_);
        }

        std::uint64_t CurrentHandles::input_bytes() const noexcept
        {
            std::uint64_t bytes = 0;
            for (const BufferHandle& input : inputs())
                bytes += input.size_bytes;
            return bytes;
        }
    } // namespace Distributed
} // namespace SushiRuntime
