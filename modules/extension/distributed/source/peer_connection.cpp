/**************************************************************************/
/* peer_connection.cpp                                                    */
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
 * @file peer_connection.cpp
 * @brief Runs the reader and the writer of one TCP connection.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#include "peer_connection.hpp"

#include <array>
#include <system_error>
#include <utility>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/distributed/distributed_log_category.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Holds the most bytes the writer copies behind a header. */
            constexpr std::size_t K_COALESCED_PAYLOAD_BYTES = 4096;
        } // namespace

        PeerConnection::PeerConnection(PeerID peer, ProvedLink link,
                                       const PeerConnectionOptions& options,
                                       TransportEvents& events)
            : peer_(peer), socket_(std::move(link.socket)), info_(std::move(link.info)),
              options_(options), events_(events), encoder_(link.keys), decoder_(link.keys),
              outbox_(options.control_queue_frames)
        {

        }

        PeerConnection::~PeerConnection()
        {
            stop();
        }

        void PeerConnection::start()
        {
            running_threads_.store(2);
            try
            {
                writer_ = std::thread([this] { write_loop(); });
            }
            catch (const std::system_error& error)
            {
                running_threads_.store(0);
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY,
                             "cannot start the writer thread for {}: {}; the connection is "
                             "dropped",
                             info_.endpoint, error.what());
                return;
            }

            try
            {
                reader_ = std::thread([this] { read_loop(); });
            }
            catch (const std::system_error& error)
            {
                running_threads_.fetch_sub(1);
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY,
                             "cannot start the reader thread for {}: {}; the connection is "
                             "dropped",
                             info_.endpoint, error.what());
                outbox_.close();
            }
        }

        SendStatus PeerConnection::send(MessageType type,
                                        SushiRuntime::span<const std::byte> payload)
        {
            return outbox_.push_control(type, payload);
        }

        SendStatus PeerConnection::send_stream(std::unique_ptr<FrameSource> source)
        {
            return outbox_.push_stream(std::move(source));
        }

        void PeerConnection::close() noexcept
        {
            closed_locally_.store(true);
            outbox_.close();

            // A healthy write returns and lingers; this one would hold the loss back.
            if (has_spent_linger())
                socket_.shutdown();
        }

        void PeerConnection::stop() noexcept
        {
            stopping_.store(true);
            outbox_.close();
            socket_.shutdown();
            if (reader_.joinable())
                reader_.join();
            if (writer_.joinable())
                writer_.join();
        }

        bool PeerConnection::is_finished() const noexcept
        {
            return running_threads_.load() == 0;
        }

        PeerID PeerConnection::peer() const noexcept
        {
            return peer_;
        }

        std::uint64_t PeerConnection::bytes_sent() const noexcept
        {
            return bytes_sent_.load(std::memory_order_relaxed);
        }

        std::uint64_t PeerConnection::bytes_received() const noexcept
        {
            return bytes_received_.load(std::memory_order_relaxed);
        }

        void PeerConnection::read_loop() noexcept
        {
            PeerLoss loss;
            const auto returned = [&loss](std::optional<PeerLoss>&& caused)
            {
                if (!caused.has_value())
                    return true;
                loss = std::move(*caused);
                return false;
            };
            std::vector<std::byte> body;

            bool is_open = !stopping_.load() && returned(events_.connected(peer_, info_));
            while (is_open && returned(read_frame(body)))
            {
                const Wire::FrameHeader& header = decoder_.header();
                is_open = returned(events_.frame(peer_, info_.endpoint, header.type, header.flags,
                                                 {body.data(), header.payload_length}));
            }

            // The cause is settled above; from here the flag only starts the writer's linger.
            close();
            if (!stopping_.load())
                events_.lost(peer_, info_.endpoint, loss);
            running_threads_.fetch_sub(1);
        }

        std::optional<PeerLoss> PeerConnection::read_frame(std::vector<std::byte>& body)
        {
            std::array<std::byte, Wire::K_FRAME_HEADER_BYTES> header;
            SocketResult read = read_counted({header.data(), header.size()});
            if (!read.is_ok())
                return loss_of_read(read);
            if (std::optional<PeerLoss> refused =
                    decoder_.take_header({header.data(), header.size()}))
                return refused;

            // The payload passed the 1 MiB check of its header, so the growth is bounded.
            const std::size_t due = decoder_.body_bytes();
            if (body.size() < due)
                body.resize(due);
            read = read_counted({body.data(), due});
            if (!read.is_ok())
                return loss_of_read(read);
            return decoder_.take_body({body.data(), due});
        }

        SocketResult PeerConnection::read_counted(SushiRuntime::span<std::byte> bytes)
        {
            if (bytes.empty())
                return SocketResult();
            const SocketResult read = socket_.read_exact(bytes, K_WAIT_FOREVER);
            bytes_received_.fetch_add(read.transferred, std::memory_order_relaxed);
            return read;
        }

        PeerLoss PeerConnection::loss_of_read(const SocketResult& read) const
        {
            if (write_stalled_.load())
                return PeerLoss{PeerLossCause::WriteStalled,
                                "no byte left for " +
                                    std::to_string(options_.write_idle_timeout.count()) + " ms"};
            if (closed_locally_.load())
                return PeerLoss{PeerLossCause::ClosedLocally, std::string()};
            if (read.status == SocketStatus::Closed)
                return PeerLoss{PeerLossCause::ClosedByPeer, std::string()};
            return PeerLoss{PeerLossCause::IOFailed, describe(read)};
        }

        void PeerConnection::write_loop() noexcept
        {
            using Clock = std::chrono::steady_clock;

            OutboundFrame frame;
            std::vector<std::byte> head;
            head.reserve(Wire::K_FRAME_HEADER_BYTES + K_COALESCED_PAYLOAD_BYTES);
            bool is_lingering = false;
            Clock::time_point linger_end;

            while (outbox_.pop(frame, K_WAIT_FOREVER) == PopStatus::Frame && !stopping_.load())
            {
                std::chrono::milliseconds limit = options_.write_idle_timeout;
                if (closed_locally_.load())
                {
                    const Clock::time_point now = Clock::now();
                    if (!is_lingering)
                        linger_end = now + options_.close_linger;
                    is_lingering = true;
                    if (now >= linger_end)
                        break;
                    const std::chrono::milliseconds left =
                        std::chrono::duration_cast<std::chrono::milliseconds>(linger_end - now);
                    if (limit.count() < 0 || left < limit)
                        limit = left;
                }

                encoder_.encode(frame, head);
                const bool is_coalesced = frame.payload.size() <= K_COALESCED_PAYLOAD_BYTES;
                if (is_coalesced)
                    head.insert(head.end(), frame.payload.begin(), frame.payload.end());

                SocketResult written = write_timed({head.data(), head.size()}, limit);
                if (written.is_ok() && !is_coalesced)
                    written = write_timed({frame.payload.data(), frame.payload.size()}, limit);
                if (written.is_ok())
                    continue;

                if (written.status == SocketStatus::Timeout && !is_lingering)
                    write_stalled_.store(true);
                break;
            }

            outbox_.close();
            socket_.shutdown();
            running_threads_.fetch_sub(1);
        }

        SocketResult PeerConnection::write_timed(SushiRuntime::span<const std::byte> bytes,
                                                 std::chrono::milliseconds limit)
        {
            using Clock = std::chrono::steady_clock;

            write_began_ticks_.store(Clock::now().time_since_epoch().count(),
                                     std::memory_order_release);
            SocketResult written = socket_.write_all(bytes, limit);
            write_began_ticks_.store(0, std::memory_order_release);

            bytes_sent_.fetch_add(written.transferred, std::memory_order_relaxed);
            return written;
        }

        bool PeerConnection::has_spent_linger() const noexcept
        {
            using Clock = std::chrono::steady_clock;

            const Clock::rep began = write_began_ticks_.load(std::memory_order_acquire);
            if (began == 0)
                return false;
            return Clock::now() - Clock::time_point(Clock::duration(began)) >=
                   options_.close_linger;
        }

    } // namespace Distributed
} // namespace SushiRuntime
