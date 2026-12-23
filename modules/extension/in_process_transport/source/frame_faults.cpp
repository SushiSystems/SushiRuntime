/**************************************************************************/
/* frame_faults.cpp                                                       */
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
 * @file frame_faults.cpp
 * @brief Defines FrameFaults: the cut links, the policy call and the parked frames.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#include "frame_faults.hpp"

#include <algorithm>
#include <random>
#include <utility>

#include <SushiRuntime/log/logger.hpp>

#include <SushiRuntime/in_process_transport/in_process_transport_log_category.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Caps the frames FaultAction::Hold may park; one above the cap is dropped. */
            constexpr std::size_t K_MAX_HELD_FRAMES = 100000;

            /** @brief Puts a frame to a policy. */
            FaultAction decide(const FaultPolicy& policy, const InProcessLink& link,
                               LinkSide destination, const OutboundFrame& frame)
            {
                FaultedFrame faulted;
                faulted.direction = destination == LinkSide::Worker
                                        ? FrameDirection::MasterToWorker
                                        : FrameDirection::WorkerToMaster;
                faulted.worker_index = link.worker_index;
                faulted.type = frame.type;
                faulted.flags = frame.flags;
                faulted.payload = {frame.payload.data(), frame.payload.size()};
                return policy(faulted);
            }
        } // namespace

        void FrameFaults::set_policy(FaultPolicy policy)
        {
            std::shared_ptr<const FaultPolicy> shared;
            if (policy)
                shared = std::make_shared<const FaultPolicy>(std::move(policy));
            std::lock_guard<std::mutex> lock(mutex_);
            policy_.swap(shared);
        }

        void FrameFaults::set_cut(std::size_t worker_index, bool cut)
        {
            std::lock_guard<std::mutex> lock(mutex_);
            if (cut)
                cut_workers_.insert(worker_index);
            else
                cut_workers_.erase(worker_index);
        }

        bool FrameFaults::is_cut(std::size_t worker_index) const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return cut_workers_.count(worker_index) != 0;
        }

        void FrameFaults::carry(const std::shared_ptr<InProcessLink>& link, LinkSide destination,
                                OutboundFrame&& frame)
        {
            std::shared_ptr<const FaultPolicy> policy;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (cut_workers_.count(link->worker_index) != 0)
                    return;
                policy = policy_;
            }

            const FaultAction action = policy == nullptr
                                           ? FaultAction::Deliver
                                           : decide(*policy, *link, destination, frame);
            if (action == FaultAction::Drop)
                return;

            Inbound item;
            item.link = link;
            item.frame = std::move(frame);
            if (action == FaultAction::Hold)
            {
                hold(destination, std::move(item));
                return;
            }
            if (action == FaultAction::Duplicate)
                send_to(destination, Inbound(item));
            send_to(destination, std::move(item));
        }

        std::size_t FrameFaults::held_count() const
        {
            std::lock_guard<std::mutex> lock(mutex_);
            return held_.size();
        }

        void FrameFaults::release_held(std::uint64_t shuffle_seed)
        {
            std::vector<HeldFrame> released;
            {
                std::lock_guard<std::mutex> lock(mutex_);
                released.swap(held_);
                is_overflowing_ = false;
            }
            if (shuffle_seed != 0 && released.size() > 1)
            {
                std::mt19937_64 generator(shuffle_seed);
                std::shuffle(released.begin(), released.end(), generator);
            }
            for (HeldFrame& held : released)
                send_to(held.destination, std::move(held.item));
        }

        void FrameFaults::hold(LinkSide destination, Inbound&& item)
        {
            {
                std::lock_guard<std::mutex> lock(mutex_);
                if (held_.size() < K_MAX_HELD_FRAMES)
                {
                    held_.push_back(HeldFrame{destination, std::move(item)});
                    return;
                }
                if (std::exchange(is_overflowing_, true))
                    return;
            }
            SR_LOG_WARN(K_IN_PROCESS_TRANSPORT_LOG_CATEGORY,
                        "the fabric holds {} frames, its limit; every further held frame is "
                        "dropped until flush_held()",
                        K_MAX_HELD_FRAMES);
        }
    } // namespace Distributed
} // namespace SushiRuntime
