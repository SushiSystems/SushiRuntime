/**************************************************************************/
/* worker_directory.hpp                                                   */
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
 * @file worker_directory.hpp
 * @brief Declares WorkerDirectory, the master's record of each peer, its liveness and its slots.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstddef>
#include <cstdint>
#include <map>
#include <mutex>
#include <optional>
#include <string>
#include <unordered_map>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/worker_device_profile.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

#include <SushiRuntime/offload_coordination/worker_chooser.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Names how far a peer has come. */
        enum class PeerStanding : std::uint8_t
        {
            Unknown,    /**< The directory never knew the peer or has forgotten it. */
            Connected,  /**< It is connected and has not registered. */
            Registered, /**< It is a worker; it stays one until it is removed. */
        };

        /** @brief Describes a peer the directory has just forgotten. */
        struct RemovedPeer
        {
            /** @brief Tells whether the peer was in the directory at all. */
            bool known = false;

            /** @brief Tells whether it had registered as a worker. */
            bool registered = false;

            /** @brief Holds the worker's name; empty when it had not registered. */
            std::string name;

            /** @brief Holds the endpoint the transport reported. */
            std::string endpoint;
        };

        /** @brief Describes who a registered worker is, for the line that logs it. */
        struct WorkerIdentity
        {
            /** @brief Holds the name it registered with. */
            std::string name;

            /** @brief Holds the endpoint the transport reported. */
            std::string endpoint;

            /** @brief Holds the build it registered with. */
            std::string build_id;
        };

        /** @brief Holds one device of an alive worker that runs parts, as list_devices() gives it. */
        struct WorkerDeviceEntry
        {
            PeerID worker;                     /**< The worker. */
            std::size_t device_index = 0;      /**< Index of the device in the worker's own list. */
            DeviceFacts facts;                 /**< Kind, name, memory and key. */
            Wire::WorkerDeviceProfile profile; /**< Its static profile; empty when none came. */
            std::uint32_t rtt_micros = 0;      /**< Microseconds the worker's last PING took. */
            double bytes_per_second = 0.0;     /**< Weighted bandwidth of its output transfers. */
        };

        /**
         * @brief Keeps one session per connected peer: who it is, whether it lives, what it holds.
         *
         * A worker's id is the value of its PeerID. The directory owns one mutex, held only
         * inside its members; the single call it makes while holding it is
         * WorkerChooser::choose(). It calls no other brick, no transport and no sink.
         * alive_count() reads an atomic. Any thread may call any member.
         */
        class SUSHIRUNTIME_API WorkerDirectory final
        {
            public:
                /** @brief Builds an open, empty directory. */
                WorkerDirectory();

                /** @brief Destroys the directory. */
                ~WorkerDirectory();

                WorkerDirectory(const WorkerDirectory&) = delete;
                WorkerDirectory& operator=(const WorkerDirectory&) = delete;
                WorkerDirectory(WorkerDirectory&&) = delete;
                WorkerDirectory& operator=(WorkerDirectory&&) = delete;

                /** @brief Adds a peer that has just connected; its time to register starts now. */
                void add_peer(PeerID peer, std::string endpoint,
                              std::chrono::steady_clock::time_point now);

                /**
                 * @brief Registers a connected peer as a worker that takes no task yet.
                 * @return False when the peer is not connected, is registered already or the
                 *         directory is closed; nothing changed then.
                 */
                [[nodiscard]] bool
                register_worker(PeerID peer, Wire::WorkerRegistration registration,
                                std::chrono::steady_clock::time_point now);

                /**
                 * @brief Lets a registered worker take tasks.
                 *
                 * The worker is alive from here, its kernels count toward supports() and
                 * wait_for_workers() wakes. A closed directory and a peer that is no worker
                 * change nothing.
                 * @pre Called once per worker, after its WELCOME was sent.
                 */
                void open_worker(PeerID worker);

                /**
                 * @brief Forgets a peer; a worker stops counting as alive and its kernels stop
                 *        counting toward supports().
                 */
                RemovedPeer remove_peer(PeerID peer);

                /** @brief Returns how far a peer has come. */
                [[nodiscard]] PeerStanding standing(PeerID peer) const;

                /** @brief Refreshes a peer's liveness; called for every frame it sends. */
                void note_frame(PeerID peer, std::chrono::steady_clock::time_point now);

                /** @brief Records the round trip and the free memory a PONG reports. */
                void note_pong(PeerID peer, std::uint32_t rtt_micros, std::uint64_t free_mem);

                /**
                 * @brief Records an output chunk; the last one of a transfer weighs the transfer's
                 *        bandwidth into the worker's.
                 *
                 * The first chunk opens the transfer and its own bytes are not counted, since the
                 * time they took to cross is not seen. A transfer of one chunk measures nothing.
                 */
                void note_output_chunk(PeerID peer, std::uint64_t bytes, bool last,
                                       std::chrono::steady_clock::time_point now);

                /** @brief Records the queue depth and the cache size a HEARTBEAT reports. */
                void note_heartbeat(PeerID peer, std::uint32_t queue_depth,
                                    std::uint64_t cache_bytes);

                /**
                 * @brief Shows @p chooser the alive workers and counts one task or part on the
                 *        worker it chooses.
                 *
                 * A closed directory shows none.
                 * @return Nothing when it chose none or one that is at its max_jobs.
                 */
                [[nodiscard]] std::optional<PeerID> take_slot(WorkerChooser& chooser);

                /**
                 * @brief Counts one task or part less on a worker, never below 0.
                 *
                 * Called once for each slot taken, when the task or part has ended or did not
                 * leave.
                 */
                void free_slot(PeerID worker) noexcept;

                /**
                 * @brief Lists the workers silent for longer than @p liveness and marks each not
                 *        alive, so no slot of it is taken; remove_peer() follows the close.
                 * @param out Receives the peers, appended; each is listed once.
                 */
                void take_silent(std::chrono::steady_clock::time_point now,
                                 std::chrono::milliseconds liveness, std::vector<PeerID>& out);

                /**
                 * @brief Lists the peers that connected more than @p limit ago and have not
                 *        registered.
                 * @param out Receives the peers, appended; each is listed once.
                 */
                void take_unregistered(std::chrono::steady_clock::time_point now,
                                       std::chrono::milliseconds limit, std::vector<PeerID>& out);

                /** @brief Appends every alive worker, for a PING or a BUFFER_RELEASE to each. */
                void list_workers(std::vector<PeerID>& out) const;

                /** @brief Appends every connected peer, registered or not, also once closed. */
                void list_peers(std::vector<PeerID>& out) const;

                /** @brief Returns whether an alive worker has a kernel for this operation. */
                [[nodiscard]] bool supports(OperationID op) const;

                /** @brief Returns the number of alive workers; reads an atomic. */
                [[nodiscard]] std::size_t alive_count() const noexcept;

                /**
                 * @brief Blocks on a condition, without polling, until @p count workers are
                 *        alive, the timeout passes or close() is called.
                 * @return True when the count was reached; false once close() was called.
                 */
                [[nodiscard]] bool wait_for_workers(std::size_t count,
                                                    std::chrono::milliseconds timeout);

                /**
                 * @brief Blocks on a condition, without polling, until every peer was removed or
                 *        the timeout passes.
                 * @return The number of peers that are still connected.
                 */
                [[nodiscard]] std::size_t wait_until_empty(std::chrono::milliseconds timeout);

                /** @brief Returns who a registered worker is, or nothing for any other peer. */
                [[nodiscard]] std::optional<WorkerIdentity> identity(PeerID worker) const;

                /** @brief Appends one snapshot per alive worker. */
                void snapshot(std::chrono::steady_clock::time_point now,
                              std::vector<WorkerSnapshot>& out) const;

                /** @brief Appends one entry per device of every alive worker that runs parts. */
                void list_devices(std::vector<WorkerDeviceEntry>& out) const;

                /**
                 * @brief Returns a number that rises whenever list_devices() may list other devices;
                 *        reads an atomic.
                 */
                [[nodiscard]] std::uint64_t device_generation() const noexcept;

                /**
                 * @brief Stops offering a worker for parts and listing its devices until it is
                 *        removed: its engine runs no part.
                 */
                void refuse_parts(PeerID worker);

                /**
                 * @brief Marks every worker not alive, as a lost peer is, and wakes every waiter.
                 *
                 * From here on no slot is taken, supports() is false for every operation and no
                 * peer registers. The sessions stay until remove_peer() forgets them.
                 */
                void close() noexcept;

            private:
                /** @brief Holds the session of one peer. */
                struct Session
                {
                    /** @brief Whether the peer registered as a worker. */
                    bool is_registered = false;

                    /** @brief Whether the peer is a worker that takes tasks. */
                    bool is_alive = false;

                    /** @brief Whether take_unregistered() listed the peer. */
                    bool is_overdue_listed = false;

                    /** @brief Whether the worker is given parts; refuse_parts() clears it. */
                    bool runs_parts = true;

                    /** @brief The endpoint the transport reported. */
                    std::string endpoint;

                    /** @brief What the worker said of itself when it registered. */
                    Wire::WorkerRegistration worker;

                    /** @brief Tasks and parts counted on the worker and not freed. */
                    std::uint32_t inflight = 0;

                    /** @brief The round trip of the last PONG in microseconds. */
                    std::uint32_t rtt_micros = 0;

                    /** @brief The weighted bandwidth of its output transfers; 0 before one. */
                    double bytes_per_second = 0.0;

                    /** @brief When the output transfer in progress opened; empty when none is. */
                    std::optional<std::chrono::steady_clock::time_point> transfer_started;

                    /** @brief Bytes of the transfer in progress after its first chunk. */
                    std::uint64_t transfer_bytes = 0;

                    /** @brief The queue depth of the last HEARTBEAT. */
                    std::uint32_t queue_depth = 0;

                    /** @brief The free memory of the last PONG in bytes. */
                    std::uint64_t free_mem = 0;

                    /** @brief The cache size of the last HEARTBEAT in bytes. */
                    std::uint64_t cache_bytes = 0;

                    /** @brief The time add_peer() was given. */
                    std::chrono::steady_clock::time_point connected_at;

                    /** @brief The time of the last frame of the peer. */
                    std::chrono::steady_clock::time_point last_frame;
                };

                /** @brief Returns what a chooser sees of an alive worker. */
                [[nodiscard]] static WorkerOffer offer_of(std::uint32_t id,
                                                          const Session& session) noexcept;

                /** @brief Returns the session of a registered worker, or null; needs the mutex. */
                [[nodiscard]] Session* worker_session(PeerID worker) noexcept;

                /** @brief Marks a worker not alive and uncounts it; called under the mutex. */
                void retire(Session& session) noexcept;

                /// @brief Guards the sessions; held across WorkerChooser::choose() only.
                mutable std::mutex mutex_;

                /// @brief Wakes every wait when a worker opens, a peer is removed or close() runs.
                std::condition_variable changed_;

                /// @brief The number of alive workers, for alive_count().
                std::atomic<std::size_t> alive_count_{0};

                /// @brief Raised under the mutex by a registration, a retirement and a refusal of parts.
                std::atomic<std::uint64_t> device_generation_{0};

                /// @brief Set by close().
                bool closed_ = false;

                /// @brief The sessions by the value of their PeerID, in rising order.
                std::map<std::uint32_t, Session> sessions_;

                /// @brief The number of alive workers per operation id value.
                std::unordered_map<std::uint32_t, std::size_t> workers_per_operation_;

                /// @brief The workers shown to a chooser; reused by every take_slot().
                std::vector<WorkerOffer> offers_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
