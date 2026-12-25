/**************************************************************************/
/* master_link.cpp                                                        */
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
 * @file master_link.cpp
 * @brief Implements MasterLink: the registration, the heartbeat and the master watch.
 * @author Mustafa Garip
 * @see modules/extension/master_link/README.md
 */

#include <SushiRuntime/master_link/master_link.hpp>

#include <algorithm>
#include <exception>
#include <optional>
#include <string>
#include <utility>

#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/wire/departure_words.hpp>
#include <SushiRuntime/frame_transport/control_frame.hpp>
#include <SushiRuntime/frame_transport/logged_attempt.hpp>

#include <SushiRuntime/master_link/master_link_log_category.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns what an operator does about a link that has ended this way. */
            constexpr const char* remedy_of(LinkEnd end) noexcept
            {
                switch (end)
                {
                    case LinkEnd::RejectedAuthentication:
                        return "give both machines the same secret file";
                    case LinkEnd::ProtocolMismatch:
                        return "build both from one commit and check the master's address";
                    case LinkEnd::MasterUnreachable:
                        return "check that the master runs and its port is open";
                    case LinkEnd::MasterLost:
                    case LinkEnd::MasterLeft:
                    case LinkEnd::Stopped:
                    case LinkEnd::Running:
                        break;
                }
                return "start the worker again once the master runs";
            }
        } // namespace

        LinkEnd MasterLink::end_of_search() const noexcept
        {
            if (last_refusal_ == PeerRefusalCause::WrongProof)
                return LinkEnd::RejectedAuthentication;
            if (last_refusal_ == PeerRefusalCause::VersionMismatch ||
                last_refusal_ == PeerRefusalCause::NotAHandshake)
                return LinkEnd::ProtocolMismatch;
            if (has_master_left_)
                return LinkEnd::MasterLeft;
            return ever_registered_ ? LinkEnd::MasterLost : LinkEnd::MasterUnreachable;
        }

        MasterLink::TimePoint MasterLink::last_frame() const noexcept
        {
            return TimePoint(std::chrono::steady_clock::duration(
                last_frame_ticks_.load(std::memory_order_relaxed)));
        }

        void MasterLink::stamp_frame() noexcept
        {
            last_frame_ticks_.store(steady_time(clock_).time_since_epoch().count(),
                                    std::memory_order_relaxed);
        }

        void MasterLink::forget_connection() noexcept
        {
            peer_ = PeerID{};
            phase_ = Phase::Idle;
            last_words_.clear();
            watched_peer_.store(0, std::memory_order_relaxed);
        }

        bool MasterLink::finish(LinkEnd end)
        {
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                LinkEnd expected = LinkEnd::Running;
                if (!end_.compare_exchange_strong(expected, end))
                    return false;
            }
            changed_.notify_all();
            return true;
        }

        MasterLink::MasterLink(Transport& transport, const Wire::WorkerRegistration& worker,
                               MasterLinkOptions options, const Clock& clock)
            : transport_(transport), worker_(worker), options_(std::move(options)), clock_(clock)
        {
            options_.heartbeat_interval =
                std::max(options_.heartbeat_interval, std::chrono::milliseconds(1));
        }

        MasterLink::~MasterLink()
        {
            stop();
        }

        void MasterLink::start()
        {
            thread_ = std::thread(&MasterLink::run, this);
        }

        void MasterLink::stop() noexcept
        {
            leaving_.store(true, std::memory_order_release);
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                stopping_ = true;
            }
            changed_.notify_all();
            if (thread_.joinable())
                thread_.join();
            finish(LinkEnd::Stopped);
        }

        void MasterLink::on_connected(PeerID peer)
        {
            if (end() != LinkEnd::Running || leaving_.load(std::memory_order_acquire))
            {
                transport_.close_peer(peer);
                return;
            }

            {
                const std::lock_guard<std::mutex> lock(mutex_);
                forget_connection();
                peer_ = peer;
                phase_ = Phase::Registering;
                last_refusal_.reset();
                has_master_left_ = false;
                register_at_ = steady_time(clock_);
                watched_peer_.store(peer.value, std::memory_order_relaxed);
                stamp_frame();
            }
            changed_.notify_all();
            send_control(transport_, peer, worker_);
        }

        LinkChange MasterLink::on_welcome(PeerID peer, const Wire::WelcomeMessage& welcome)
        {
            bool new_session = false;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (end() != LinkEnd::Running || peer_ != peer || phase_ != Phase::Registering)
                    return LinkChange::None;

                new_session = !ever_registered_ || session_ != welcome.session_id;
                registrations_.fetch_add(1, std::memory_order_relaxed);

                phase_ = Phase::Registered;
                failures_ = 0;
                session_ = welcome.session_id;
                ever_registered_ = true;
                liveness_ = std::chrono::milliseconds(welcome.liveness_timeout_ms);
                heartbeat_at_ = steady_time(clock_) + options_.heartbeat_interval;
                stamp_frame();
                chunk_bytes_.store(welcome.chunk_bytes, std::memory_order_relaxed);
            }
            changed_.notify_all();

            SR_LOG_INFO(K_MASTER_LINK_LOG_CATEGORY,
                        "registered with master (peer {}) as worker {}: liveness {} ms, chunks "
                        "of {} bytes, {} session",
                        peer.value, welcome.worker_id, welcome.liveness_timeout_ms,
                        welcome.chunk_bytes, new_session ? "new" : "known");
            return new_session ? LinkChange::RegisteredNewSession : LinkChange::Registered;
        }

        void MasterLink::on_reject(PeerID peer, const Wire::RejectMessage& reject)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (peer_ != peer)
                return;
            last_words_ = Wire::reject_reason_words(reject.reason);
            if (!reject.text.empty())
                last_words_.append(" (").append(reject.text).append(")");
        }

        void MasterLink::on_ping(PeerID peer, const Wire::PingMessage& ping)
        {
            {
                // A PONG from a link that is not registered would keep a master waiting on it.
                const std::lock_guard<std::mutex> lock(mutex_);
                if (peer_ != peer || phase_ != Phase::Registered)
                    return;
            }

            Wire::PongMessage pong;
            pong.token = ping.token;
            if (options_.free_memory_probe)
                pong.free_mem = options_.free_memory_probe();

            send_control(transport_, peer, pong);
        }

        void MasterLink::on_goodbye(PeerID peer, const Wire::GoodbyeMessage& goodbye)
        {
            const std::string words = Wire::goodbye_words(goodbye);
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (peer_ != peer)
                    return;
                has_master_left_ = goodbye.reason != Wire::GoodbyeReason::Liveness;
                last_words_ = "it " + words;
                if (phase_ == Phase::Registered)
                    phase_ = Phase::Closing;
            }

            SR_LOG_INFO(K_MASTER_LINK_LOG_CATEGORY,
                        "master (peer {}) {}; this worker closes the connection", peer.value,
                        words);
            transport_.close_peer(peer);
        }

        void MasterLink::note_frame(PeerID peer) noexcept
        {
            if (watched_peer_.load(std::memory_order_relaxed) == peer.value)
                stamp_frame();
        }

        LinkChange MasterLink::on_lost(PeerID peer, const PeerLoss& loss)
        {
            std::string why = Wire::loss_cause_words(loss.cause);
            if (!loss.text.empty())
                why.append(" (").append(loss.text).append(")");

            bool was_registered = false;
            bool has_left = false;
            std::uint64_t failure = 0;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                if (peer_ != peer)
                    return LinkChange::None;

                has_left = has_master_left_;
                was_registered = phase_ == Phase::Registered || phase_ == Phase::Closing;
                if (!was_registered)
                    failure = ++failures_;
                if (!last_words_.empty())
                    why = last_words_;
                forget_connection();
            }
            changed_.notify_all();

            if (leaving_.load(std::memory_order_acquire))
            {
                SR_LOG_DEBUG(K_MASTER_LINK_LOG_CATEGORY,
                             "connection to the master (peer {}) ended while this worker "
                             "leaves: {}",
                             peer.value, why);
                return LinkChange::None;
            }

            if (has_left)
                SR_LOG_DEBUG(K_MASTER_LINK_LOG_CATEGORY,
                             "connection to the master (peer {}) ended in order: {}", peer.value,
                             why);
            else if (was_registered)
                SR_LOG_WARN(K_MASTER_LINK_LOG_CATEGORY,
                            "master (peer {}) lost: {}; queued jobs are dropped and the "
                            "transport decides whether to reconnect",
                            peer.value, why);
            else if (is_logged_attempt(failure))
                SR_LOG_WARN(K_MASTER_LINK_LOG_CATEGORY,
                            "master (peer {}) did not register this worker: {}; failure {}, the "
                            "transport decides whether to reconnect",
                            peer.value, why, failure);
            return was_registered ? LinkChange::Disconnected : LinkChange::None;
        }

        void MasterLink::on_refused(const PeerRefusal& refusal)
        {
            std::uint64_t failure = 0;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                last_refusal_ = refusal.cause;
                failure = ++failures_;
            }

            if (is_logged_attempt(failure))
                SR_LOG_WARN(K_MASTER_LINK_LOG_CATEGORY,
                            "no session with the master at {}: {}{}{}; failure {}",
                            refusal.endpoint, Wire::refusal_cause_words(refusal.cause),
                            refusal.text.empty() ? "" : ": ", refusal.text, failure);
        }

        LinkChange MasterLink::on_connect_abandoned(const std::string& cause)
        {
            if (leaving_.load(std::memory_order_acquire))
            {
                SR_LOG_DEBUG(K_MASTER_LINK_LOG_CATEGORY,
                             "the transport stopped connecting to the master while this worker "
                             "leaves: {}",
                             cause);
                return LinkChange::None;
            }

            LinkEnd end = LinkEnd::MasterUnreachable;
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                end = end_of_search();
            }
            if (!finish(end))
                return LinkChange::Ended;

            if (end == LinkEnd::MasterLeft)
                SR_LOG_INFO(K_MASTER_LINK_LOG_CATEGORY,
                            "{}; the master had said GOODBYE, so this worker ends in order", cause);
            else
                SR_LOG_ERROR(K_MASTER_LINK_LOG_CATEGORY,
                             "{}; {}; this worker serves no one from here on", cause,
                             remedy_of(end));
            return LinkChange::Ended;
        }

        void MasterLink::say_goodbye() noexcept
        {
            leaving_.store(true, std::memory_order_release);
            changed_.notify_all();
            try
            {
                const std::optional<PeerID> peer = master();
                if (!peer)
                    return;

                Wire::GoodbyeMessage goodbye;
                goodbye.reason = Wire::GoodbyeReason::Shutdown;
                goodbye.text = "worker stopping";
                send_control(transport_, *peer, goodbye);
            }
            catch (const std::exception& error)
            {
                SR_LOG_WARN(K_MASTER_LINK_LOG_CATEGORY,
                            "GOODBYE to the master was not sent: {}; the master finds the "
                            "worker gone when the connection closes",
                            error.what());
            }
            catch (...)
            {
                SR_LOG_WARN(K_MASTER_LINK_LOG_CATEGORY,
                            "GOODBYE to the master was not sent: unknown exception; the master "
                            "finds the worker gone when the connection closes");
            }
        }

        std::optional<PeerID> MasterLink::master() const
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (phase_ != Phase::Registered)
                return std::nullopt;
            return peer_;
        }

        std::uint32_t MasterLink::chunk_bytes() const noexcept
        {
            return chunk_bytes_.load(std::memory_order_relaxed);
        }

        LinkEnd MasterLink::end() const noexcept
        {
            return end_.load(std::memory_order_acquire);
        }

        LinkEnd MasterLink::wait_for_end(std::chrono::milliseconds timeout)
        {
            std::unique_lock<std::mutex> lock(mutex_);
            changed_.wait_for(lock, timeout, [this]
                              {
                                  return end() != LinkEnd::Running;
                              });
            return end();
        }

        std::uint64_t MasterLink::registrations() const noexcept
        {
            return registrations_.load(std::memory_order_relaxed);
        }

        std::uint64_t MasterLink::reconnects() const noexcept
        {
            const std::uint64_t accepted = registrations();
            return accepted == 0 ? 0 : accepted - 1;
        }

        std::optional<MasterLink::TimePoint> MasterLink::step()
        {
            std::unique_lock<std::mutex> lock(mutex_);
            return tick(lock).first;
        }

        std::pair<std::optional<MasterLink::TimePoint>, bool> MasterLink::tick(
            std::unique_lock<std::mutex>& lock)
        {
            const bool is_leaving = leaving_.load(std::memory_order_acquire);
            LinkTickInput input;
            input.running = end() == LinkEnd::Running && !is_leaving;
            input.ended = end() != LinkEnd::Running && !is_leaving;
            input.transport_stopped = transport_stopped_;
            input.phase = phase_;
            input.last_frame = last_frame();
            input.liveness = liveness_;
            input.heartbeat_at = heartbeat_at_;
            input.register_at = register_at_;
            input.heartbeat_interval = options_.heartbeat_interval;

            const TimePoint at = steady_time(clock_);
            const PeerID peer = peer_;
            const LinkTick plan = plan_link_tick(input, at);
            transport_stopped_ = plan.transport_stopped;
            phase_ = plan.phase;
            heartbeat_at_ = plan.heartbeat_at;
            register_at_ = plan.register_at;
            if (plan.action == LinkAction::Wait)
                return {plan.wake, false};

            lock.unlock();
            try
            {
                if (plan.action == LinkAction::StopTransport)
                {
                    SR_LOG_DEBUG(K_MASTER_LINK_LOG_CATEGORY,
                                 "the link to the master ended; stopping its transport, "
                                 "which connects no more");
                    transport_.stop();
                }
                else if (plan.action == LinkAction::CloseSilent)
                {
                    SR_LOG_WARN(K_MASTER_LINK_LOG_CATEGORY,
                                "no frame from master (peer {}) for {} ms (limit {} ms); "
                                "closing the connection so the transport can reconnect",
                                peer.value, plan.silence.count(), plan.limit.count());
                    transport_.close_peer(peer);
                }
                else if (plan.action == LinkAction::Register)
                {
                    SR_LOG_DEBUG(K_MASTER_LINK_LOG_CATEGORY,
                                 "no WELCOME from master (peer {}) within {} ms; REGISTER is "
                                 "sent again",
                                 peer.value, options_.heartbeat_interval.count());
                    send_control(transport_, peer, worker_);
                }
                else
                {
                    const Wire::HeartbeatMessage heartbeat =
                        options_.heartbeat_probe ? options_.heartbeat_probe()
                                                 : Wire::HeartbeatMessage{};
                    send_control(transport_, peer, heartbeat);
                }
            }
            catch (const std::exception& error)
            {
                SR_LOG_ERROR(K_MASTER_LINK_LOG_CATEGORY,
                             "the heartbeat thread failed a step toward master (peer {}): "
                             "{}; the thread keeps running",
                             peer.value, error.what());
            }
            catch (...)
            {
                SR_LOG_ERROR(K_MASTER_LINK_LOG_CATEGORY,
                             "the heartbeat thread failed a step toward master (peer {}): "
                             "unknown exception; the thread keeps running",
                             peer.value);
            }
            lock.lock();

            // A stopped transport reports no loss, so the connection is forgotten here.
            if (plan.action == LinkAction::StopTransport)
                forget_connection();
            return {std::nullopt, true};
        }

        void MasterLink::run() noexcept
        {
            std::unique_lock<std::mutex> lock(mutex_);
            while (!stopping_)
            {
                const auto [wake, acted] = tick(lock);
                if (acted)
                    continue;

                if (wake)
                    changed_.wait_for(lock, *wake - steady_time(clock_));
                else
                    changed_.wait(lock);
            }
        }

    } // namespace Distributed
} // namespace SushiRuntime
