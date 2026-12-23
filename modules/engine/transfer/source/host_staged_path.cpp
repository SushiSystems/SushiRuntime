/**************************************************************************/
/* host_staged_path.cpp                                                   */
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
 * @file host_staged_path.cpp
 * @brief Implements HostStagedPath.
 * @see modules/engine/transfer/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/transfer/host_staged_path.hpp>

#include <algorithm>
#include <cstddef>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/sycl/error_translation.hpp>
#include <SushiRuntime/sycl/host_join.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /**
             * @brief Returns the event that work on the copy's other queue waits for, to run
             *        after @p event.
             * @param queue The queue @p event was submitted to.
             * @param two_contexts Whether the copy's two queues have different contexts.
             * @return @p event, or, with two contexts, that of a host join after it.
             */
            [[nodiscard]] sycl::event for_other_queue(sycl::queue& queue, const sycl::event& event,
                                                      bool two_contexts)
            {
                return two_contexts ? Internal::SYCL::submit_host_join(queue, {event}) : event;
            }
        } // namespace

        HostStagedPath::HostStagedPath(const SpaceQueues& queues, const StagingRings& rings,
                                       CopySubmitter& submitter, TransferObserver* observer) noexcept
            : queues_(&queues), rings_(&rings), observer_(observer), submitter_(&submitter)
        {

        }

        std::string_view HostStagedPath::name() const noexcept
        {
            return K_NAME;
        }

        TransferPathID HostStagedPath::id() const noexcept
        {
            return K_ID;
        }

        bool HostStagedPath::connects(const Memory::MemorySpace& source,
                                      const Memory::MemorySpace& destination) const
        {
            const bool source_host = source.is_host_memory();
            const bool destination_host = destination.is_host_memory();
            if (source_host && destination_host)
                return false;
            if (source_host)
                return queues_->queue_of(destination.id()) != nullptr;
            if (destination_host)
                return queues_->queue_of(source.id()) != nullptr;
            return queues_->queue_of(source.id()) != nullptr && queues_->queue_of(destination.id()) != nullptr;
        }

        Result<sycl::event> HostStagedPath::copy(const TransferRequest& request, const std::vector<sycl::event>& dependencies)
        {
            sycl::queue* const from_queue = queues_->queue_of(request.source);
            sycl::queue* const to_queue = queues_->queue_of(request.destination);
            if (from_queue == nullptr && to_queue == nullptr)
                return make_error(Error{ErrorCode::InvalidArgument, "host staged: neither space has a queue."});

            sycl::event done;
            if (from_queue == nullptr || to_queue == nullptr || request.bytes == 0)
            {
                sycl::queue* const device_queue = to_queue != nullptr ? to_queue : from_queue;
                const Result<void> submitted = Internal::SYCL::translate_exceptions([&]()
                {
                    done = submitter_->submit(*device_queue, request.to, request.from, request.bytes, dependencies);
                });
                if (!submitted)
                    return make_error(Error{submitted.error()});
            }
            else
            {
                StagingRing* const ring = rings_->ring_of(from_queue->get_context());
                if (ring == nullptr)
                    return make_error(Error{ErrorCode::InvalidArgument,
                                            "host staged: the source's context has no staging ring."});
                const std::size_t slot_bytes = ring->shape().slot_bytes;
                const auto* const from = static_cast<const std::byte*>(request.from);
                auto* const to = static_cast<std::byte*>(request.to);
                const bool two_contexts = from_queue->get_context() != to_queue->get_context();
                std::vector<sycl::event> after_previous_chunk;
                for (std::size_t offset = 0; offset < request.bytes; offset += slot_bytes)
                {
                    const std::size_t chunk = std::min(slot_bytes, request.bytes - offset);
                    const Result<StagingSlot> acquired = ring->acquire();
                    if (!acquired)
                        return make_error(Error{acquired.error()});
                    const StagingSlot slot = acquired.value();
                    // The slot is written after its last reader; no leg waits on the other context.
                    std::vector<sycl::event> into_slot = dependencies;
                    into_slot.push_back(slot.previous_use);
                    sycl::event last_use = slot.previous_use;
                    const Result<void> staged = Internal::SYCL::translate_exceptions([&]()
                    {
                        last_use = submitter_->submit(*from_queue, slot.data, from + offset, chunk, into_slot);
                        after_previous_chunk.push_back(
                            for_other_queue(*from_queue, last_use, two_contexts));
                        done = submitter_->submit(*to_queue, to + offset, slot.data, chunk,
                                                  after_previous_chunk);
                        last_use = done;
                        last_use = for_other_queue(*to_queue, done, two_contexts);
                    });
                    ring->retire(slot, last_use);
                    if (!staged)
                        return make_error(Error{staged.error()});
                    after_previous_chunk.assign(1, done);
                }
            }
            if (observer_ != nullptr)
                observer_->copied(TransferRecord{name(), request.source, request.destination, request.bytes, K_ID});
            return done;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
