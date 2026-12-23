/**************************************************************************/
/* buffer_sharing.cpp                                                     */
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
 * @file buffer_sharing.cpp
 * @brief Defines BufferSharing.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/buffer_sharing.hpp>

#include <exception>
#include <vector>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/frame_transport/control_frame.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

#include <SushiRuntime/offload_coordination/handle_ownership.hpp>
#include <SushiRuntime/offload_coordination/offload_coordination_log_category.hpp>
#include <SushiRuntime/offload_coordination/producer_table.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        BufferSharing::BufferSharing(SharedBuffers& buffers, ProducerTable& producers,
                                     const WorkerDirectory& directory,
                                     Transport& transport) noexcept
            : buffers_(buffers),
              producers_(producers),
              directory_(directory),
              transport_(transport)
        {

        }

        void BufferSharing::share(GlobalHandle handle, std::size_t bytes)
        {
            if (classify_ownership(handle, K_MASTER_MACHINE) != OwnershipStatus::Owned)
            {
                SR_LOG_WARN(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                            "a handle of machine {} was not shared: machine {} does not own it; "
                            "its nodes stay with their owner",
                            handle.machine(), K_MASTER_MACHINE);
                return;
            }
            buffers_.share(handle, bytes);
        }

        void BufferSharing::retire(GlobalHandle handle) noexcept
        {
            try
            {
                const GlobalHandle released = buffers_.unshare(handle);
                if (released.is_null())
                    return;

                producers_.forget(released);

                std::vector<PeerID> workers;
                directory_.list_workers(workers);
                Wire::BufferReleaseMessage release;
                release.id = released;
                for (const PeerID worker : workers)
                    send_control(transport_, worker, release);
            }
            catch (const std::exception& error)
            {
                SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "BUFFER_RELEASE was not sent: {}; the workers' cache budgets evict "
                             "the buffers",
                             error.what());
            }
            catch (...)
            {
                SR_LOG_DEBUG(K_OFFLOAD_COORDINATION_LOG_CATEGORY,
                             "BUFFER_RELEASE was not sent: unknown exception; the workers' cache "
                             "budgets evict the buffers");
            }
        }
    } // namespace Distributed
} // namespace SushiRuntime
