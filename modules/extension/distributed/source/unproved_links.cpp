/**************************************************************************/
/* unproved_links.cpp                                                     */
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
 * @file unproved_links.cpp
 * @brief Implements UnprovedLinks: the places, the turns and the refusals.
 * @author Mustafa Garip
 * @see docs/design/LAYERED_EXECUTION/LINK_SECURITY.md
 */

#include "unproved_links.hpp"

#include <memory>
#include <utility>

#include <SushiRuntime/frame_transport/guarded_events.hpp>
#include <SushiRuntime/link_security/master_handshake.hpp>
#include <SushiRuntime/link_security/unproved_places.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        UnprovedLinks::UnprovedLinks(std::size_t places, std::chrono::milliseconds limit,
                                     SushiRuntime::span<const std::uint8_t> secret,
                                     TransportEvents& events)
            : places_(places), limit_(limit), secret_(secret), events_(events)
        {

        }

        void UnprovedLinks::add(Socket socket, std::uint64_t now_ns)
        {
            UnprovedLink link(std::move(socket), std::make_unique<MasterHandshake>(secret_),
                              now_ns, limit_);
            const LinkProgress opened = link.open();
            if (opened.state == HandshakeState::Refused)
            {
                report(opened.refusal);
                return;
            }

            if (links_.size() >= places_)
                give_up_place(link.address());
            links_.push_back(std::move(link));
        }

        void UnprovedLinks::append_handles(std::vector<NativeSocketHandle>& handles) const
        {
            for (const UnprovedLink& link : links_)
                handles.push_back(link.native_handle());
        }

        std::vector<ProvedLink> UnprovedLinks::advance(const std::vector<bool>& ready,
                                                       std::uint64_t now_ns)
        {
            std::vector<ProvedLink> proved;
            std::vector<UnprovedLink> open;
            open.reserve(links_.size());
            for (std::size_t index = 0; index < links_.size(); ++index)
            {
                UnprovedLink& link = links_[index];
                LinkProgress progress;
                if ((index < ready.size() && ready[index]) || link.is_overdue(now_ns))
                    progress = link.advance(now_ns, std::chrono::milliseconds::zero());

                if (progress.state == HandshakeState::Proven)
                    proved.push_back(link.release());
                else if (progress.state == HandshakeState::Refused)
                    report(progress.refusal);
                else
                    open.push_back(std::move(link));
            }
            links_ = std::move(open);
            return proved;
        }

        void UnprovedLinks::give_up_place(const std::string& address)
        {
            std::vector<std::string> holders;
            holders.reserve(links_.size());
            for (const UnprovedLink& link : links_)
                holders.push_back(link.address());
            const std::size_t given_up = place_to_give_up(
                SushiRuntime::span<const std::string>(holders.data(), holders.size()), address);

            PeerRefusal refusal;
            refusal.cause = PeerRefusalCause::PlaceTaken;
            refusal.endpoint = links_[given_up].endpoint();
            links_.erase(links_.begin() + static_cast<std::ptrdiff_t>(given_up));
            report(refusal);
        }

        void UnprovedLinks::report(const PeerRefusal& refusal) noexcept
        {
            GuardedEvents(events_).refused(refusal);
        }
    } // namespace Distributed
} // namespace SushiRuntime
