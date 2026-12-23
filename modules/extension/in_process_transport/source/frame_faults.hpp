/**************************************************************************/
/* frame_faults.hpp                                                       */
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
 * @file frame_faults.hpp
 * @brief Declares FrameFaults, which decides what befalls a frame between two endpoints.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <mutex>
#include <unordered_set>
#include <vector>

#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/in_process_transport/in_process_fabric.hpp>

#include "in_process_link.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Puts each frame of a fabric to its cut links and its fault policy.
         *
         * One mutex guards the members; it is never held across a policy call or a call into an
         * endpoint. Any thread may call any member.
         */
        class FrameFaults final
        {
            public:
                /** @brief Builds a set of links that lose nothing. */
                FrameFaults() = default;

                FrameFaults(const FrameFaults&) = delete;
                FrameFaults& operator=(const FrameFaults&) = delete;
                FrameFaults(FrameFaults&&) = delete;
                FrameFaults& operator=(FrameFaults&&) = delete;

                /** @brief Sets the policy of every later frame; an empty one delivers all. */
                void set_policy(FaultPolicy policy);

                /** @brief Cuts or restores a worker's link. */
                void set_cut(std::size_t worker_index, bool cut);

                /** @brief Returns whether a worker's link is cut. */
                [[nodiscard]] bool is_cut(std::size_t worker_index) const;

                /**
                 * @brief Passes a frame to one side of a link, as the link and the policy allow.
                 * @param frame Moved from only when it is delivered or held.
                 */
                void carry(const std::shared_ptr<InProcessLink>& link, LinkSide destination,
                           OutboundFrame&& frame);

                /** @brief Returns the number of frames the policy has parked. */
                [[nodiscard]] std::size_t held_count() const;

                /**
                 * @brief Delivers every parked frame.
                 * @param shuffle_seed Seed of the order; 0 keeps the order of arrival.
                 */
                void release_held(std::uint64_t shuffle_seed);

            private:
                /** @brief Holds a frame the policy parked. */
                struct HeldFrame
                {
                    LinkSide destination; /**< The side that receives it. */
                    Inbound item;         /**< The frame and its link. */
                };

                /** @brief Parks a frame until release_held(); drops it above the limit. */
                void hold(LinkSide destination, Inbound&& item);

                /// @brief Guards every member below.
                mutable std::mutex mutex_;

                /// @brief The workers whose link is cut.
                std::unordered_set<std::size_t> cut_workers_;

                /// @brief The policy frames are put to; null delivers every frame.
                std::shared_ptr<const FaultPolicy> policy_;

                /// @brief The parked frames, in the order they arrived.
                std::vector<HeldFrame> held_;

                /// @brief Set by the first frame dropped above the limit, until the next release.
                bool is_overflowing_ = false;
        };
    } // namespace Distributed
} // namespace SushiRuntime
