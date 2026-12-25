/**************************************************************************/
/* master_link.hpp                                                        */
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
 * @file master_link.hpp
 * @brief Declares MasterLink, the worker's registration, its heartbeat and the master watch.
 * @author Mustafa Garip
 * @see modules/extension/master_link/README.md
 */

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstdint>
#include <functional>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>

#include <SushiRuntime/core/clock.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

#include <SushiRuntime/master_link/link_tick.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Holds the link's timing and what it asks of the worker. */
        struct MasterLinkOptions
        {
            /** @brief Holds the time between two HEARTBEAT frames. */
            std::chrono::milliseconds heartbeat_interval{1000};

            /** @brief Returns the HEARTBEAT to send; called on the heartbeat thread, unlocked. */
            std::function<Wire::HeartbeatMessage()> heartbeat_probe;

            /** @brief Returns free device memory for PONG; called on the reader thread. */
            std::function<std::uint64_t()> free_memory_probe;
        };

        /**
         * @brief Names why a link stopped serving, or that it still serves.
         */
        enum class LinkEnd : std::uint8_t
        {
            Running,                /**< The link serves, or is between two connections. */
            Stopped,                /**< stop() was called. */
            MasterUnreachable,      /**< The transport never reached the master and gave up. */
            RejectedAuthentication, /**< The master holds another secret. */
            ProtocolMismatch,       /**< The peer speaks another version, or is no master. */
            MasterLost,             /**< The master went away and the transport does not retry. */
            MasterLeft,             /**< It said GOODBYE first; the transport does not retry. */
        };

        /**
         * @brief Names what a call changed, so the agent can act on its other bricks.
         */
        enum class LinkChange : std::uint8_t
        {
            None,                 /**< Nothing the agent must act on. */
            Registered,           /**< WELCOME arrived from the session known before. */
            RegisteredNewSession, /**< WELCOME from another session: clear cache and ids. */
            Disconnected,         /**< The master is gone: discard the queued jobs. */
            Ended,                /**< The link reached a final LinkEnd; see end(). */
        };

        /**
         * @brief Registers with the master on each connection and watches that it stays there.
         *
         * The transport's threads call the on_ members; the link's own thread sends HEARTBEAT,
         * sends REGISTER again when no WELCOME came within one interval, and closes the peer
         * when no frame came for the liveness timeout WELCOME carried. The link owns one
         * mutex and releases it before it calls the transport or a probe.
         */
        class SUSHIRUNTIME_API MasterLink final
        {
            public:
                /**
                 * @brief Builds a link; no thread runs until start().
                 * @param worker The REGISTER of this worker; outlives the link.
                 * @param clock Read for every interval of the link; outlives the link.
                 */
                MasterLink(Transport& transport, const Wire::WorkerRegistration& worker,
                           MasterLinkOptions options, const Clock& clock);

                /** @brief Calls stop(). */
                ~MasterLink();

                MasterLink(const MasterLink&) = delete;
                MasterLink& operator=(const MasterLink&) = delete;
                MasterLink(MasterLink&&) = delete;
                MasterLink& operator=(MasterLink&&) = delete;

                /** @brief Starts the heartbeat thread; called once, before the transport starts. */
                void start();

                /**
                 * @brief Does what is due at the clock's time, on the calling thread.
                 *
                 * The thread calls it in a loop; a test that owns the clock calls it instead.
                 * @return When the next watch or heartbeat is due, or nothing when none is.
                 */
                std::optional<std::chrono::steady_clock::time_point> step();

                /** @brief Joins the heartbeat thread; a Running end becomes Stopped. */
                void stop() noexcept;

                /** @brief Sends REGISTER, or closes the peer of an ended link. */
                void on_connected(PeerID peer);

                /** @brief Records the session, the liveness timeout and the chunk size. */
                LinkChange on_welcome(PeerID peer, const Wire::WelcomeMessage& welcome);

                /** @brief Records why the master refused, for the line of the loss that follows. */
                void on_reject(PeerID peer, const Wire::RejectMessage& reject);

                /** @brief Answers a PING with its token and the free memory probe's value. */
                void on_ping(PeerID peer, const Wire::PingMessage& ping);

                /**
                 * @brief Closes the connection of a master that said GOODBYE; the loss follows
                 *        from the transport.
                 *
                 * That loss is no warning, and a connect abandoned after it ends the link as
                 * MasterLeft. A GOODBYE for liveness gives this worker up, so both go as after a
                 * master lost.
                 */
                void on_goodbye(PeerID peer, const Wire::GoodbyeMessage& goodbye);

                /** @brief Refreshes the master's liveness; called for every frame. */
                void note_frame(PeerID peer) noexcept;

                /**
                 * @brief Forgets the connection.
                 * @return Disconnected when it was registered; None otherwise.
                 */
                LinkChange on_lost(PeerID peer, const PeerLoss& loss);

                /** @brief Records a connection whose other end proved nothing, and logs it. */
                void on_refused(const PeerRefusal& refusal);

                /**
                 * @brief Ends the link as the last refusal says.
                 *
                 * Without a refusal it is MasterLeft after a master's GOODBYE, MasterLost after a
                 * registration, else MasterUnreachable.
                 * @param cause Why the transport gave up, for the log line.
                 * @return None, and nothing ends, once the link is leaving.
                 */
                LinkChange on_connect_abandoned(const std::string& cause);

                /**
                 * @brief Queues GOODBYE(shutdown) to the master when registered.
                 *
                 * From here on the link is leaving: a loss or an abandoned connect is logged at
                 * DEBUG and changes no end.
                 */
                void say_goodbye() noexcept;

                /** @brief Returns the peer the link is registered with, or nothing. */
                [[nodiscard]] std::optional<PeerID> master() const;

                /** @brief Returns the chunk size of the current session; 0 before WELCOME. */
                [[nodiscard]] std::uint32_t chunk_bytes() const noexcept;

                /** @brief Returns Running, or the final end. */
                [[nodiscard]] LinkEnd end() const noexcept;

                /** @brief Blocks until the end is not Running, or the timeout; returns end(). */
                [[nodiscard]] LinkEnd wait_for_end(std::chrono::milliseconds timeout);

                /** @brief Returns how many WELCOME frames this link accepted. */
                [[nodiscard]] std::uint64_t registrations() const noexcept;

                /** @brief Returns the registrations after the first. */
                [[nodiscard]] std::uint64_t reconnects() const noexcept;

            private:
                /** @brief Names the points the link's intervals are measured in. */
                using TimePoint = std::chrono::steady_clock::time_point;

                /** @brief Names how far the registration on the connection has come. */
                using Phase = LinkPhase;

                /** @brief Returns the end a link comes to that connects no more; mutex held. */
                [[nodiscard]] LinkEnd end_of_search() const noexcept;

                /** @brief Returns when the last frame of the watched connection arrived. */
                [[nodiscard]] TimePoint last_frame() const noexcept;

                /** @brief Records a frame of the watched connection as arriving at this instant. */
                void stamp_frame() noexcept;

                /** @brief Forgets the connection and keeps the sessions seen; mutex held. */
                void forget_connection() noexcept;

                /**
                 * @brief Moves a Running link to its final end and wakes whoever waits for it.
                 * @return False when the link had ended before.
                 */
                bool finish(LinkEnd end);

                /** @brief Runs the heartbeat and the two watches until stop(). */
                void run() noexcept;

                /**
                 * @brief Plans what is due, does it with the mutex released, and returns the wake.
                 * @param lock Holds the mutex on entry and on return.
                 * @return The next due time, nothing when none is, and whether anything was done.
                 */
                std::pair<std::optional<TimePoint>, bool> tick(std::unique_lock<std::mutex>& lock);

                /// @brief Guards the session state; released before any call out.
                mutable std::mutex mutex_;

                /// @brief Wakes wait_for_end() and ends the heartbeat sleep.
                std::condition_variable changed_;

                /// @brief Carries the link's frames and closes a silent master.
                Transport& transport_;

                /// @brief The REGISTER of this worker.
                const Wire::WorkerRegistration& worker_;

                /// @brief Timing and probes.
                MasterLinkOptions options_;

                /// @brief Read for every interval of the link.
                const Clock& clock_;

                /// @brief The heartbeat thread.
                std::thread thread_;

                /// @brief Set by stop().
                bool stopping_ = false;

                /**
                 * @brief Set once the link's thread has stopped the transport of an ended link.
                 *
                 * An event cannot call Transport::stop(), so the thread does it when finish()
                 * wakes it; a transport that is stopped connects no more.
                 */
                bool transport_stopped_ = false;

                /**
                 * @brief Set by say_goodbye() and stop(): the worker is leaving on its own.
                 *
                 * From then on a loss or an abandoned connect is what the worker asked for:
                 * it is logged at DEBUG, changes no end, and a new connection is closed.
                 */
                std::atomic<bool> leaving_{false};

                /// @brief Running, or the final end.
                std::atomic<LinkEnd> end_{LinkEnd::Running};

                /// @brief Chunk size of the current session.
                std::atomic<std::uint32_t> chunk_bytes_{0};

                /// @brief WELCOME frames accepted, the first one included.
                std::atomic<std::uint64_t> registrations_{0};

                /// @brief The connection the link registers or is registered on; 0 for none.
                PeerID peer_;

                /// @brief How far the registration on that connection has come.
                Phase phase_ = Phase::Idle;

                /// @brief What the master's REJECT or GOODBYE said on that connection, or empty.
                std::string last_words_;

                /// @brief Why the last connection proved nothing; nothing after one that did.
                std::optional<PeerRefusalCause> last_refusal_;

                /// @brief Whether the master of the last connection said GOODBYE and left.
                bool has_master_left_ = false;

                /// @brief Counts the connections since the last WELCOME that came to nothing.
                std::uint64_t failures_ = 0;

                /// @brief The session id of the last registration.
                std::uint64_t session_ = 0;

                /// @brief Whether the link has registered at least once.
                bool ever_registered_ = false;

                /// @brief The silence after which the master counts as lost; 0 means no watch.
                std::chrono::milliseconds liveness_{0};

                /// @brief When the newest REGISTER went out.
                TimePoint register_at_{};

                /// @brief When the next HEARTBEAT is due.
                TimePoint heartbeat_at_{};

                /// @brief The value of peer_, read by note_frame() without the mutex.
                std::atomic<std::uint32_t> watched_peer_{0};

                /// @brief The arrival of the last frame from watched_peer_, in clock ticks.
                std::atomic<std::chrono::steady_clock::rep> last_frame_ticks_{0};
        };

    } // namespace Distributed
} // namespace SushiRuntime
