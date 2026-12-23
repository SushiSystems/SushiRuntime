/**************************************************************************/
/* unproved_link.cpp                                                      */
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
 * @file unproved_link.cpp
 * @brief Implements UnprovedLink: the reads, the replies and the limit.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#include "unproved_link.hpp"

#include <algorithm>
#include <array>
#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Marks a socket call that returns at once. */
            constexpr std::chrono::milliseconds K_NO_WAIT{0};

            /** @brief Counts the bytes one read of a handshake takes at most. */
            constexpr std::size_t K_READ_BYTES = 128;

            /** @brief Bounds the reads that empty a refused connection. */
            constexpr int K_DRAIN_READS = 64;
        } // namespace

        UnprovedLink::UnprovedLink(Socket socket, std::unique_ptr<LinkHandshake> handshake,
                                   std::uint64_t now_ns, std::chrono::milliseconds limit)
            : socket_(std::move(socket)), handshake_(std::move(handshake)),
              deadline_ns_(now_ns + static_cast<std::uint64_t>(
                                        std::chrono::nanoseconds(limit).count()))
        {
            endpoint_ = socket_.peer_endpoint(other_end_).is_ok() ? other_end_.to_string()
                                                                  : "an unnamed address";
        }

        LinkProgress UnprovedLink::open()
        {
            return settle(handshake_->open());
        }

        LinkProgress UnprovedLink::advance(std::uint64_t now_ns, std::chrono::milliseconds wait)
        {
            std::array<std::byte, K_READ_BYTES> buffer;
            for (;;)
            {
                const std::size_t due = std::min(handshake_->wanted(), buffer.size());
                const SocketResult read = socket_.read_exact({buffer.data(), due}, wait);
                if (read.transferred > 0)
                {
                    const LinkProgress progress =
                        settle(handshake_->take({buffer.data(), read.transferred}));
                    if (progress.state != HandshakeState::Open)
                        return progress;
                }
                if (read.status == SocketStatus::Timeout)
                    break;
                if (!read.is_ok())
                    return ended(read);
            }

            LinkProgress progress;
            if (is_overdue(now_ns))
            {
                progress.state = HandshakeState::Refused;
                progress.refusal.cause = PeerRefusalCause::TimedOut;
                progress.refusal.endpoint = endpoint_;
            }
            return progress;
        }

        bool UnprovedLink::is_overdue(std::uint64_t now_ns) const noexcept
        {
            return now_ns >= deadline_ns_;
        }

        NativeSocketHandle UnprovedLink::native_handle() const noexcept
        {
            return socket_.native_handle();
        }

        const std::string& UnprovedLink::address() const noexcept
        {
            return other_end_.host;
        }

        const std::string& UnprovedLink::endpoint() const noexcept
        {
            return endpoint_;
        }

        ProvedLink UnprovedLink::release()
        {
            return ProvedLink{std::move(socket_), PeerDescription{endpoint_}, std::move(keys_)};
        }

        LinkProgress UnprovedLink::settle(HandshakeStep step)
        {
            LinkProgress progress;
            progress.state = step.state;
            progress.refusal = std::move(step.refusal);
            progress.refusal.endpoint = endpoint_;
            keys_ = std::move(step.keys);

            if (step.reply.empty())
                return progress;
            const SocketResult written =
                socket_.write_all({step.reply.data(), step.reply.size()}, K_NO_WAIT);
            if (progress.state == HandshakeState::Refused)
                drain();
            else if (!written.is_ok())
                return ended(written);
            return progress;
        }

        LinkProgress UnprovedLink::ended(const SocketResult& failure) const
        {
            LinkProgress progress;
            progress.state = HandshakeState::Refused;
            progress.refusal.cause = PeerRefusalCause::ConnectionEnded;
            progress.refusal.endpoint = endpoint_;
            progress.refusal.text = failure.status == SocketStatus::Closed
                                        ? std::string(to_text(failure.status))
                                        : describe(failure);
            return progress;
        }

        void UnprovedLink::drain() noexcept
        {
            std::array<std::byte, K_READ_BYTES> buffer;
            for (int read = 0; read < K_DRAIN_READS; ++read)
                if (!socket_.read_exact({buffer.data(), buffer.size()}, K_NO_WAIT).is_ok())
                    return;
        }
    } // namespace Distributed
} // namespace SushiRuntime
