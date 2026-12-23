/**************************************************************************/
/* local_completion.cpp                                                   */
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
 * @file local_completion.cpp
 * @brief Defines LocalCompletion.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/local_completion.hpp>

#include <exception>
#include <optional>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

#include <SushiRuntime/offload_coordination/offload_attempts.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/offload_handles.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        LocalCompletion::LocalCompletion(SharedBuffers& buffers,
                                         ProducerTable& producers) noexcept
            : buffers_(buffers), producers_(producers)
        {

        }

        void LocalCompletion::complete(Internal::Graph::Node& node) noexcept
        {
            const Internal::Graph::OffloadState* const state = node.offload_state();
            if (state == nullptr)
                return;

            clear_attempts(node);

            if (state->live_writes)
            {
                buffers_.bump_handles(SushiRuntime::span<const GlobalHandle>(
                    state->live_writes->data(), state->live_writes->size()));
                record_live(node, *state->live_writes);
                return;
            }

            auto* const baked = static_cast<OffloadHandles*>(state->payload.get());
            if (baked == nullptr)
                return;

            const SushiRuntime::span<BufferHandle> written = baked->outputs();
            if (written.empty())
                return;

            buffers_.bump(written);
            record(node, SushiRuntime::span<const BufferHandle>(written.data(), written.size()));
        }

        void LocalCompletion::record(Internal::Graph::Node& node,
                                     SushiRuntime::span<const BufferHandle> written) noexcept
        {
            try
            {
                producers_.record_local(written, &node);
            }
            catch (const std::exception& error)
            {
                SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "the producer of a local write was not recorded: {}; a lost worker "
                             "cannot rebuild it",
                             error.what());
            }
        }

        void LocalCompletion::record_live(Internal::Graph::Node& node,
                                          const std::vector<GlobalHandle>& writes) noexcept
        {
            std::vector<BufferHandle> written;
            try
            {
                written.reserve(writes.size());
                for (const GlobalHandle handle : writes)
                    if (const std::optional<BufferHandle> current = buffers_.lookup(handle))
                        written.push_back(*current);
            }
            catch (const std::exception& error)
            {
                SR_LOG_ERROR(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "the producer of a local write was not recorded: {}; a lost worker "
                             "cannot rebuild it",
                             error.what());
                return;
            }
            record(node, SushiRuntime::span<const BufferHandle>(written.data(), written.size()));
        }
    } // namespace Distributed
} // namespace SushiRuntime
