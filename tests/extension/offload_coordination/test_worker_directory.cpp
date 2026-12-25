/**************************************************************************/
/* test_worker_directory.cpp                                              */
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
 * @file test_worker_directory.cpp
 * @brief Tests the sessions, the liveness, the slots and the close of WorkerDirectory.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/machine/operating_system.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

#include <SushiRuntime/offload_coordination/worker_chooser.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

using namespace SushiRuntime;

namespace WorkerDirectoryTests
{
    using namespace SushiRuntime::Distributed;

    namespace
    {
        using std::chrono::milliseconds;

        /** @brief Names the first peer of a test. */
        constexpr PeerID K_FIRST{1};

        /** @brief Names the second peer of a test. */
        constexpr PeerID K_SECOND{2};

        /** @brief Names the third peer of a test. */
        constexpr PeerID K_THIRD{3};

        /** @brief Names a peer no test adds to the directory. */
        constexpr PeerID K_STRANGER{9};

        /** @brief Holds a wait no test outlasts; a wake that never comes hangs the test. */
        constexpr milliseconds K_UNTIL_WOKEN = std::chrono::hours(24);

        /** @brief Holds the time a peer has to register. */
        constexpr milliseconds K_REGISTRATION_LIMIT(5000);

        /** @brief Holds the silence after which a worker is taken. */
        constexpr milliseconds K_LIVENESS(500);

        /** @brief Names an operation only the first worker of a test runs. */
        constexpr OperationID K_RARE_OPERATION{101};

        /** @brief Names an operation every worker of a test runs. */
        constexpr OperationID K_COMMON_OPERATION{202};

        /** @brief Names an operation no worker of a test runs. */
        constexpr OperationID K_ABSENT_OPERATION{303};

        /** @brief Returns a fixed time point @p offset after the tests' zero. */
        std::chrono::steady_clock::time_point at(milliseconds offset)
        {
            return std::chrono::steady_clock::time_point(std::chrono::hours(1)) + offset;
        }

        /** @brief Returns the values of the given peer ids. */
        std::vector<std::uint32_t> values_of(const std::vector<PeerID>& peers)
        {
            std::vector<std::uint32_t> values;
            for (const PeerID peer : peers)
                values.push_back(peer.value);
            return values;
        }

        /** @brief Returns the registration of "worker" with these kernels and slots. */
        Wire::WorkerRegistration registration_with(std::vector<OperationID> operations,
                                             std::uint32_t max_jobs)
        {
            Wire::WorkerRegistration registration;
            registration.build_id = "build-a";
            registration.facts.name = "worker";
            registration.operations = std::move(operations);
            registration.max_jobs = max_jobs;
            return registration;
        }

        /** @brief Chooses the worker at a set position and keeps what it was shown. */
        class PositionChooser final : public WorkerChooser
        {
            public:
                /** @brief Builds a chooser of the worker at @p position, or of none. */
                explicit PositionChooser(std::optional<std::size_t> position) : position_(position)
                {

                }

                /** @brief Records the workers and returns the set position. */
                std::optional<std::size_t> choose(span<const WorkerOffer> offers) override
                {
                    for (const WorkerOffer& offer : offers)
                    {
                        ids.push_back(offer.load.worker_id);
                        loads.push_back(offer.load);
                        has_room.push_back(offer.has_room());
                        runs_rare.push_back(offer.runs(K_RARE_OPERATION));
                        runs_parts.push_back(offer.runs_parts);
                    }
                    return position_;
                }

                /// @brief The ids of the workers it was shown.
                std::vector<int> ids;

                /// @brief What a policy may know of each; its facts point into the directory.
                std::vector<WorkerLoad> loads;

                /// @brief Whether each had a free slot.
                std::vector<bool> has_room;

                /// @brief Whether each has the kernel of K_RARE_OPERATION.
                std::vector<bool> runs_rare;

                /// @brief Whether each is given parts.
                std::vector<bool> runs_parts;

            private:
                /// @brief The position choose() returns.
                std::optional<std::size_t> position_;
        };

        /** @brief Holds the directory of one test. */
        class WorkerDirectoryFixture : public ::testing::Test
        {
            protected:
                /** @brief Connects a peer at time @p now under an endpoint named by its id. */
                void connect(PeerID peer, std::chrono::steady_clock::time_point now)
                {
                    directory_.add_peer(peer, "10.0.0." + std::to_string(peer.value) + ":7000",
                                        now);
                }

                /** @brief Connects a peer, registers it with these kernels and slots and opens it. */
                bool register_worker(PeerID peer, std::vector<OperationID> operations,
                                     std::uint32_t max_jobs,
                                     std::chrono::steady_clock::time_point now)
                {
                    connect(peer, now);
                    const bool registered = directory_.register_worker(
                        peer, registration_with(std::move(operations), max_jobs), now);
                    directory_.open_worker(peer);
                    return registered;
                }

                /** @brief Registers K_FIRST with both operations, K_SECOND with the common one. */
                bool register_two_workers()
                {
                    return register_worker(K_FIRST, {K_RARE_OPERATION, K_COMMON_OPERATION}, 4,
                                           at(milliseconds(0))) &&
                           register_worker(K_SECOND, {K_COMMON_OPERATION}, 4, at(milliseconds(0)));
                }

                /** @brief Lets the first of two workers fall silent and lists the silent ones. */
                std::vector<PeerID> take_the_silent_first()
                {
                    directory_.note_frame(K_SECOND, at(milliseconds(900)));
                    std::vector<PeerID> silent;
                    directory_.take_silent(at(milliseconds(1000)), K_LIVENESS, silent);
                    return silent;
                }

                /** @brief Takes a slot of the alive worker at @p position. */
                std::optional<PeerID> take_slot(std::size_t position)
                {
                    PositionChooser chooser{position};
                    return directory_.take_slot(chooser);
                }

                /** @brief Returns the snapshots at time @p now. */
                std::vector<WorkerSnapshot> snapshot(std::chrono::steady_clock::time_point now)
                {
                    std::vector<WorkerSnapshot> workers;
                    directory_.snapshot(now, workers);
                    return workers;
                }

                /** @brief Returns the devices the directory lists. */
                std::vector<WorkerDeviceEntry> devices()
                {
                    std::vector<WorkerDeviceEntry> listed;
                    directory_.list_devices(listed);
                    return listed;
                }

                /** @brief Holds the directory under test. */
                WorkerDirectory directory_;
        };

        /** @brief Names the fixture of the tests that touch memory and one mutex only. */
        class Small_WorkerDirectory : public WorkerDirectoryFixture
        {

        };

        /** @brief Names the fixture of the tests that run a second thread that waits. */
        class Medium_WorkerDirectory : public WorkerDirectoryFixture
        {

        };
    } // namespace

    /** @brief Tests how far a peer has come from before its connection to after its removal. */
    TEST_F(Small_WorkerDirectory, APeerStandsUnknownConnectedRegisteredAndUnknownAgain)
    {
        EXPECT_EQ(directory_.standing(K_FIRST), PeerStanding::Unknown);

        connect(K_FIRST, at(milliseconds(0)));
        EXPECT_EQ(directory_.standing(K_FIRST), PeerStanding::Connected);

        ASSERT_TRUE(directory_.register_worker(K_FIRST, registration_with({}, 4),
                                               at(milliseconds(0))));
        EXPECT_EQ(directory_.standing(K_FIRST), PeerStanding::Registered);

        ASSERT_TRUE(directory_.remove_peer(K_FIRST).known);
        EXPECT_EQ(directory_.standing(K_FIRST), PeerStanding::Unknown);
    }

    /** @brief Tests that a peer that is not connected registers no worker. */
    TEST_F(Small_WorkerDirectory, APeerThatIsNotConnectedDoesNotRegister)
    {
        EXPECT_FALSE(directory_.register_worker(
            K_STRANGER, registration_with({K_COMMON_OPERATION}, 4), at(milliseconds(0))));

        EXPECT_EQ(directory_.alive_count(), 0u);
        EXPECT_FALSE(directory_.supports(K_COMMON_OPERATION));
    }

    /** @brief Tests that a registered worker is offered and counted once it is opened. */
    TEST_F(Small_WorkerDirectory, ARegisteredWorkerTakesTasksOnceItIsOpened)
    {
        connect(K_FIRST, at(milliseconds(0)));
        ASSERT_TRUE(directory_.register_worker(K_FIRST, registration_with({K_COMMON_OPERATION}, 4),
                                               at(milliseconds(0))));
        EXPECT_EQ(directory_.alive_count(), 0u);
        EXPECT_FALSE(directory_.supports(K_COMMON_OPERATION));

        directory_.open_worker(K_FIRST);

        EXPECT_EQ(directory_.alive_count(), 1u);
        EXPECT_TRUE(directory_.supports(K_COMMON_OPERATION));
    }

    /** @brief Tests that a peer that has not registered cannot be opened. */
    TEST_F(Small_WorkerDirectory, AConnectedPeerIsNotOpened)
    {
        connect(K_FIRST, at(milliseconds(0)));

        directory_.open_worker(K_FIRST);

        EXPECT_EQ(directory_.alive_count(), 0u);
    }

    /** @brief Tests that a worker registers once and keeps what it registered with. */
    TEST_F(Small_WorkerDirectory, ASecondRegistrationOfAWorkerChangesNothing)
    {
        ASSERT_TRUE(register_worker(K_FIRST, {K_COMMON_OPERATION}, 4, at(milliseconds(0))));

        EXPECT_FALSE(directory_.register_worker(
            K_FIRST, registration_with({K_RARE_OPERATION}, 8), at(milliseconds(1))));

        EXPECT_EQ(directory_.alive_count(), 1u);
        EXPECT_TRUE(directory_.supports(K_COMMON_OPERATION));
        EXPECT_FALSE(directory_.supports(K_RARE_OPERATION));
    }

    /** @brief Tests that the limit itself is in time and a millisecond more is not. */
    TEST_F(Small_WorkerDirectory, TakeUnregisteredListsNobodyAtTheLimitAndThePeerAfterIt)
    {
        connect(K_FIRST, at(milliseconds(0)));

        std::vector<PeerID> at_limit;
        directory_.take_unregistered(at(K_REGISTRATION_LIMIT), K_REGISTRATION_LIMIT, at_limit);
        std::vector<PeerID> past_limit;
        directory_.take_unregistered(at(K_REGISTRATION_LIMIT + milliseconds(1)),
                                     K_REGISTRATION_LIMIT, past_limit);

        EXPECT_TRUE(at_limit.empty());
        EXPECT_EQ(values_of(past_limit), (std::vector<std::uint32_t>{1}));
    }

    /** @brief Tests that the time to register runs from each peer's own connection. */
    TEST_F(Small_WorkerDirectory, TakeUnregisteredCountsFromTheConnectOfEachPeer)
    {
        connect(K_FIRST, at(milliseconds(0)));
        connect(K_THIRD, at(milliseconds(400)));

        std::vector<PeerID> overdue;
        directory_.take_unregistered(at(milliseconds(5400)), K_REGISTRATION_LIMIT, overdue);
        ASSERT_EQ(values_of(overdue), (std::vector<std::uint32_t>{1}));

        directory_.take_unregistered(at(milliseconds(5401)), K_REGISTRATION_LIMIT, overdue);
        EXPECT_EQ(values_of(overdue), (std::vector<std::uint32_t>{1, 3}));
    }

    /** @brief Tests that a peer buys no time by sending frames. */
    TEST_F(Small_WorkerDirectory, TakeUnregisteredIgnoresTheFramesASlowPeerKeepsSending)
    {
        connect(K_FIRST, at(milliseconds(0)));
        directory_.note_frame(K_FIRST, at(milliseconds(5000)));

        std::vector<PeerID> overdue;
        directory_.take_unregistered(at(milliseconds(5001)), K_REGISTRATION_LIMIT, overdue);

        EXPECT_EQ(values_of(overdue), (std::vector<std::uint32_t>{1}));
    }

    /** @brief Tests that a registered worker is never overdue. */
    TEST_F(Small_WorkerDirectory, TakeUnregisteredNeverListsARegisteredWorker)
    {
        ASSERT_TRUE(register_worker(K_SECOND, {K_COMMON_OPERATION}, 4, at(milliseconds(0))));

        std::vector<PeerID> overdue;
        directory_.take_unregistered(at(milliseconds(900000)), K_REGISTRATION_LIMIT, overdue);

        EXPECT_TRUE(overdue.empty());
    }

    /** @brief Tests that an overdue peer is listed once, however long it stays. */
    TEST_F(Small_WorkerDirectory, TakeUnregisteredListsEachPeerOnce)
    {
        connect(K_FIRST, at(milliseconds(0)));
        std::vector<PeerID> first_call;
        directory_.take_unregistered(at(milliseconds(5001)), K_REGISTRATION_LIMIT, first_call);
        ASSERT_EQ(first_call.size(), 1u);

        std::vector<PeerID> second_call;
        directory_.take_unregistered(at(milliseconds(900000)), K_REGISTRATION_LIMIT, second_call);

        EXPECT_TRUE(second_call.empty());
    }

    /** @brief Tests that a peer that never registered is known by its endpoint alone. */
    TEST_F(Small_WorkerDirectory, RemovePeerReportsAnUnregisteredPeerByItsEndpoint)
    {
        connect(K_FIRST, at(milliseconds(0)));

        const RemovedPeer removed = directory_.remove_peer(K_FIRST);

        EXPECT_TRUE(removed.known);
        EXPECT_FALSE(removed.registered);
        EXPECT_TRUE(removed.name.empty());
        EXPECT_EQ(removed.endpoint, "10.0.0.1:7000");
    }

    /** @brief Tests that a removed worker is reported with the name it registered with. */
    TEST_F(Small_WorkerDirectory, RemovePeerReportsAWorkerByNameAndEndpoint)
    {
        ASSERT_TRUE(register_worker(K_FIRST, {}, 4, at(milliseconds(0))));

        const RemovedPeer removed = directory_.remove_peer(K_FIRST);

        EXPECT_TRUE(removed.registered);
        EXPECT_EQ(removed.name, "worker");
        EXPECT_EQ(removed.endpoint, "10.0.0.1:7000");
    }

    /** @brief Tests that a peer is removed once. */
    TEST_F(Small_WorkerDirectory, RemovePeerOfAPeerAlreadyRemovedFindsNothing)
    {
        connect(K_FIRST, at(milliseconds(0)));
        ASSERT_TRUE(directory_.remove_peer(K_FIRST).known);

        EXPECT_FALSE(directory_.remove_peer(K_FIRST).known);
    }

    /** @brief Tests that a wait for no worker ends at once. */
    TEST_F(Small_WorkerDirectory, WaitForZeroWorkersIsReachedAtOnce)
    {
        EXPECT_TRUE(directory_.wait_for_workers(0, milliseconds(0)));
    }

    /** @brief Tests that a wait nobody meets ends with its timeout. */
    TEST_F(Small_WorkerDirectory, WaitForAWorkerNobodyRegisteredTimesOut)
    {
        EXPECT_FALSE(directory_.wait_for_workers(1, milliseconds(0)));
    }

    /** @brief Tests that a wait for workers that are there ends at once. */
    TEST_F(Small_WorkerDirectory, WaitForWorkersIsReachedAtOnceOnceTheCountIsAlive)
    {
        ASSERT_TRUE(register_worker(K_FIRST, {K_COMMON_OPERATION}, 4, at(milliseconds(0))));

        EXPECT_TRUE(directory_.wait_for_workers(1, milliseconds(0)));
    }

    /** @brief Tests that a registration wakes a thread that waits for it. */
    TEST_F(Medium_WorkerDirectory, WaitForWorkersWakesOnRegistration)
    {
        std::atomic<bool> reached{false};
        std::thread waiter([&] { reached = directory_.wait_for_workers(1, K_UNTIL_WOKEN); });

        const bool is_registered =
            register_worker(K_FIRST, {K_COMMON_OPERATION}, 4, at(milliseconds(0)));
        waiter.join();

        ASSERT_TRUE(is_registered);
        EXPECT_TRUE(reached.load());
    }

    /** @brief Tests that close() ends a wait whose count was not reached. */
    TEST_F(Medium_WorkerDirectory, CloseWakesAWaiterWhoseCountWasNotReached)
    {
        std::atomic<bool> reached{true};
        std::thread waiter([&] { reached = directory_.wait_for_workers(2, K_UNTIL_WOKEN); });

        directory_.close();
        waiter.join();

        EXPECT_FALSE(reached.load());
    }

    /** @brief Tests that a wait for the last peer to go counts those that stay past its limit. */
    TEST_F(Small_WorkerDirectory, WaitUntilEmptyCountsThePeersThatStay)
    {
        connect(K_THIRD, at(milliseconds(0)));
        ASSERT_TRUE(register_two_workers());

        EXPECT_EQ(directory_.wait_until_empty(milliseconds(0)), 3u);
    }

    /** @brief Tests that a wait for the last peer to go ends at once when there is none. */
    TEST_F(Small_WorkerDirectory, WaitUntilEmptyEndsAtOnceWithoutAPeer)
    {
        EXPECT_EQ(directory_.wait_until_empty(K_UNTIL_WOKEN), 0u);
    }

    /** @brief Tests that the removal of the last peer wakes a thread that waits for it. */
    TEST_F(Medium_WorkerDirectory, WaitUntilEmptyWakesOnTheLastRemoval)
    {
        connect(K_THIRD, at(milliseconds(0)));
        connect(K_FIRST, at(milliseconds(0)));
        std::atomic<std::size_t> left{2};
        std::thread waiter([&] { left = directory_.wait_until_empty(K_UNTIL_WOKEN); });

        directory_.remove_peer(K_FIRST);
        directory_.remove_peer(K_THIRD);
        waiter.join();

        EXPECT_EQ(left.load(), 0u);
    }

    /** @brief Tests that a chooser sees each alive worker by rising id, with its load. */
    TEST_F(Small_WorkerDirectory, AChooserSeesTheAliveWorkersByRisingId)
    {
        connect(K_THIRD, at(milliseconds(0)));
        ASSERT_TRUE(register_worker(K_SECOND, {K_COMMON_OPERATION}, 0, at(milliseconds(0))));
        ASSERT_TRUE(register_worker(K_FIRST, {K_RARE_OPERATION}, 4, at(milliseconds(0))));
        directory_.note_pong(K_FIRST, 250, 4096);
        directory_.refuse_parts(K_SECOND);
        PositionChooser chooser{std::nullopt};

        EXPECT_FALSE(directory_.take_slot(chooser).has_value());

        ASSERT_EQ(chooser.ids, (std::vector<int>{1, 2})) << "peer 3 has not registered";
        EXPECT_EQ(chooser.runs_rare, (std::vector<bool>{true, false}));
        EXPECT_EQ(chooser.has_room, (std::vector<bool>{true, false}));
        EXPECT_EQ(chooser.runs_parts, (std::vector<bool>{true, false}));
        EXPECT_EQ(chooser.loads[0].rtt_micros, 250u);
        EXPECT_EQ(chooser.loads[0].free_mem, 4096u);
        EXPECT_EQ(chooser.loads[0].facts->name, "worker");
    }

    /** @brief Tests that the chosen worker is returned and carries one task more. */
    TEST_F(Small_WorkerDirectory, ASlotIsCountedOnTheChosenWorker)
    {
        ASSERT_TRUE(register_two_workers());

        const std::optional<PeerID> worker = take_slot(1);

        ASSERT_TRUE(worker.has_value());
        EXPECT_EQ(worker->value, K_SECOND.value);
        const std::vector<WorkerSnapshot> workers = snapshot(at(milliseconds(1)));
        ASSERT_EQ(workers.size(), 2u);
        EXPECT_EQ(workers[0].inflight, 0u);
        EXPECT_EQ(workers[1].inflight, 1u);
    }

    /** @brief Tests that no chooser can put more on a worker than it takes. */
    TEST_F(Small_WorkerDirectory, AFullWorkerTakesNothingMoreWhateverIsChosen)
    {
        ASSERT_TRUE(register_worker(K_FIRST, {}, 1, at(milliseconds(0))));
        ASSERT_TRUE(take_slot(0).has_value());

        EXPECT_FALSE(take_slot(0).has_value());
        EXPECT_EQ(snapshot(at(milliseconds(1)))[0].inflight, 1u);
    }

    /** @brief Tests that a position past the workers shown takes no slot. */
    TEST_F(Small_WorkerDirectory, APositionPastTheWorkersTakesNoSlot)
    {
        ASSERT_TRUE(register_worker(K_FIRST, {}, 4, at(milliseconds(0))));

        EXPECT_FALSE(take_slot(1).has_value());
        EXPECT_EQ(snapshot(at(milliseconds(1)))[0].inflight, 0u);
    }

    /** @brief Tests that a slot frees once: a second call for it lowers nothing. */
    TEST_F(Small_WorkerDirectory, FreeSlotFreesOneSlotAndNeverGoesBelowNone)
    {
        ASSERT_TRUE(register_worker(K_FIRST, {}, 1, at(milliseconds(0))));
        ASSERT_TRUE(take_slot(0).has_value());

        directory_.free_slot(K_FIRST);
        directory_.free_slot(K_FIRST);

        EXPECT_TRUE(take_slot(0).has_value());
        EXPECT_FALSE(take_slot(0).has_value()) << "the second free_slot() made room for two";
    }

    /** @brief Tests that silence of exactly the limit is not too long. */
    TEST_F(Small_WorkerDirectory, TakeSilentLeavesAWorkerThatIsAtTheLimit)
    {
        ASSERT_TRUE(register_two_workers());

        std::vector<PeerID> silent;
        directory_.take_silent(at(milliseconds(500)), K_LIVENESS, silent);

        EXPECT_TRUE(silent.empty());
    }

    /** @brief Tests that the silent worker alone is listed, once. */
    TEST_F(Small_WorkerDirectory, TakeSilentListsTheSilentWorkerOnce)
    {
        ASSERT_TRUE(register_two_workers());

        EXPECT_EQ(values_of(take_the_silent_first()), (std::vector<std::uint32_t>{1}));

        EXPECT_TRUE(take_the_silent_first().empty());
    }

    /** @brief Tests that a silent worker counts, runs and takes nothing from then on. */
    TEST_F(Small_WorkerDirectory, ATakenWorkerCountsForNothing)
    {
        ASSERT_TRUE(register_two_workers());
        ASSERT_TRUE(directory_.supports(K_RARE_OPERATION));
        ASSERT_EQ(take_the_silent_first().size(), 1u);

        std::vector<PeerID> workers;
        directory_.list_workers(workers);
        PositionChooser chooser{std::nullopt};
        static_cast<void>(directory_.take_slot(chooser));

        EXPECT_EQ(directory_.alive_count(), 1u);
        EXPECT_EQ(values_of(workers), (std::vector<std::uint32_t>{2}));
        EXPECT_EQ(chooser.ids, std::vector<int>{2});
        EXPECT_FALSE(directory_.supports(K_RARE_OPERATION));
        EXPECT_TRUE(directory_.supports(K_COMMON_OPERATION)) << "the other worker has it";
    }

    /** @brief Tests that a frame that comes too late does not bring a worker back. */
    TEST_F(Small_WorkerDirectory, LateFrameDoesNotBringATakenWorkerBack)
    {
        ASSERT_TRUE(register_two_workers());
        ASSERT_EQ(take_the_silent_first().size(), 1u);

        directory_.note_frame(K_FIRST, at(milliseconds(1001)));

        EXPECT_EQ(directory_.alive_count(), 1u);
    }

    /** @brief Tests that a taken worker is removed as a worker and uncounted once. */
    TEST_F(Small_WorkerDirectory, RemovePeerReportsATakenWorkerAsRegisteredAndUncountsItOnce)
    {
        ASSERT_TRUE(register_two_workers());
        ASSERT_EQ(take_the_silent_first().size(), 1u);

        const RemovedPeer removed = directory_.remove_peer(K_FIRST);

        EXPECT_TRUE(removed.known);
        EXPECT_TRUE(removed.registered);
        EXPECT_EQ(directory_.alive_count(), 1u);
    }

    /** @brief Tests that an operation no worker named is not supported. */
    TEST_F(Small_WorkerDirectory, SupportsNoOperationNoWorkerSent)
    {
        ASSERT_TRUE(register_two_workers());

        EXPECT_FALSE(directory_.supports(K_ABSENT_OPERATION));
    }

    /** @brief Tests that a peer that has not registered is no worker in the snapshot. */
    TEST_F(Small_WorkerDirectory, SnapshotListsOnlyAPeerThatRegistered)
    {
        connect(K_FIRST, at(milliseconds(0)));
        ASSERT_TRUE(register_worker(K_SECOND, {K_COMMON_OPERATION}, 4, at(milliseconds(100))));

        const std::vector<WorkerSnapshot> workers = snapshot(at(milliseconds(1000)));

        ASSERT_EQ(workers.size(), 1u);
        EXPECT_EQ(workers[0].id, 2u);
    }

    /** @brief Tests that a snapshot holds the figures of the worker's last frames. */
    TEST_F(Small_WorkerDirectory, SnapshotReportsWhatTheWorkerSent)
    {
        ASSERT_TRUE(register_worker(K_SECOND, {K_COMMON_OPERATION}, 4, at(milliseconds(100))));
        directory_.note_pong(K_SECOND, 250, 4096);
        directory_.note_heartbeat(K_SECOND, 3, 8192);
        directory_.note_frame(K_SECOND, at(milliseconds(400)));
        ASSERT_TRUE(take_slot(0).has_value());

        const std::vector<WorkerSnapshot> workers = snapshot(at(milliseconds(1000)));

        ASSERT_EQ(workers.size(), 1u);
        EXPECT_EQ(workers[0].name, "worker");
        EXPECT_EQ(workers[0].endpoint, "10.0.0.2:7000");
        EXPECT_EQ(workers[0].inflight, 1u);
        EXPECT_EQ(workers[0].rtt_micros, 250u);
        EXPECT_EQ(workers[0].free_mem, 4096u);
        EXPECT_EQ(workers[0].queue_depth, 3u);
        EXPECT_EQ(workers[0].cache_bytes, 8192u);
        EXPECT_EQ(workers[0].ms_since_last_frame, 600u);
    }

    /** @brief Tests that a snapshot holds the facts the worker registered with. */
    TEST_F(Small_WorkerDirectory, SnapshotCarriesTheFactsOfTheWorker)
    {
        connect(K_FIRST, at(milliseconds(0)));
        Wire::WorkerRegistration registration = registration_with({}, 4);
        registration.facts.operating_system = OperatingSystem::Linux;
        registration.facts.labels = {NodeLabel{"zone", "a"}};
        registration.facts.devices = {
            DeviceFacts{DeviceKind::GPU, "Test GPU", 4096, DeviceKey{}}};
        ASSERT_TRUE(
            directory_.register_worker(K_FIRST, std::move(registration), at(milliseconds(0))));
        directory_.open_worker(K_FIRST);

        const std::vector<WorkerSnapshot> workers = snapshot(at(milliseconds(1)));

        ASSERT_EQ(workers.size(), 1u);
        const NodeFacts& facts = workers[0].facts;
        EXPECT_EQ(facts.name, "worker");
        EXPECT_EQ(facts.operating_system, OperatingSystem::Linux);
        ASSERT_EQ(facts.labels.size(), 1u);
        EXPECT_EQ(facts.labels[0].value, "a");
        ASSERT_EQ(facts.devices.size(), 1u);
        EXPECT_EQ(facts.devices[0].name, "Test GPU");
    }

    /** @brief Tests that a device is listed with its place, its key and its own profile. */
    TEST_F(Small_WorkerDirectory, AListedDeviceKeepsItsPlaceItsKeyAndItsProfile)
    {
        connect(K_FIRST, at(milliseconds(0)));
        Wire::WorkerRegistration registration = registration_with({}, 4);
        registration.facts.devices.resize(2);
        registration.facts.devices[1].key.ordinal = 5;
        registration.profiles.resize(2);
        registration.profiles[1].base_throughput = 3.0;
        ASSERT_TRUE(
            directory_.register_worker(K_FIRST, std::move(registration), at(milliseconds(0))));
        directory_.open_worker(K_FIRST);
        directory_.note_pong(K_FIRST, 250, 4096);

        const std::vector<WorkerDeviceEntry> listed = devices();

        ASSERT_EQ(listed.size(), 2u);
        EXPECT_EQ(listed[1].worker.value, K_FIRST.value);
        EXPECT_EQ(listed[1].device_index, 1u);
        EXPECT_EQ(listed[1].facts.key.ordinal, 5u);
        EXPECT_EQ(listed[1].profile.base_throughput, 3.0);
        EXPECT_EQ(listed[1].rtt_micros, 250u);
        EXPECT_TRUE(listed[0].profile.is_empty());
    }

    /** @brief Tests that a worker that was refused parts lists no device and stays a worker. */
    TEST_F(Small_WorkerDirectory, AWorkerRefusedPartsListsNoDeviceAndStaysAWorker)
    {
        connect(K_FIRST, at(milliseconds(0)));
        Wire::WorkerRegistration registration = registration_with({}, 4);
        registration.facts.devices.resize(1);
        ASSERT_TRUE(
            directory_.register_worker(K_FIRST, std::move(registration), at(milliseconds(0))));
        directory_.open_worker(K_FIRST);
        ASSERT_EQ(devices().size(), 1u);

        directory_.refuse_parts(K_FIRST);

        EXPECT_TRUE(devices().empty());
        EXPECT_EQ(directory_.alive_count(), 1u);
    }

    /**
     * @brief Tests that the device generation rises when a worker comes, refuses parts or goes, and at
     *        nothing else.
     */
    TEST_F(Small_WorkerDirectory, TheDeviceGenerationRisesOnlyWhenTheListedDevicesMayChange)
    {
        const std::uint64_t empty = directory_.device_generation();
        ASSERT_TRUE(register_worker(K_FIRST, {}, 4, at(milliseconds(0))));
        const std::uint64_t with_first = directory_.device_generation();
        directory_.note_pong(K_FIRST, 250, 4096);
        directory_.note_heartbeat(K_FIRST, 1, 64);
        const std::uint64_t after_figures = directory_.device_generation();
        directory_.refuse_parts(K_FIRST);
        const std::uint64_t refused = directory_.device_generation();
        directory_.refuse_parts(K_FIRST);
        const std::uint64_t refused_again = directory_.device_generation();
        static_cast<void>(directory_.remove_peer(K_FIRST));

        EXPECT_GT(with_first, empty);
        EXPECT_EQ(after_figures, with_first);
        EXPECT_GT(refused, with_first);
        EXPECT_EQ(refused_again, refused);
        EXPECT_GT(directory_.device_generation(), refused);
    }

    /**
     * @brief Tests that the bandwidth of a transfer counts the bytes and the time after its first
     *        chunk.
     *
     * The first chunk opens the transfer; the 4000 bytes after it arrive within 2 ms, which is
     * 2 000 000 bytes a second.
     */
    TEST_F(Small_WorkerDirectory, TheBandwidthOfATransferIsMeasuredFromItsFirstChunk)
    {
        ASSERT_TRUE(register_worker(K_FIRST, {}, 4, at(milliseconds(0))));

        directory_.note_output_chunk(K_FIRST, 1000, false, at(milliseconds(0)));
        directory_.note_output_chunk(K_FIRST, 4000, true, at(milliseconds(2)));

        PositionChooser chooser{std::nullopt};
        static_cast<void>(directory_.take_slot(chooser));
        ASSERT_EQ(chooser.loads.size(), 1u);
        EXPECT_DOUBLE_EQ(chooser.loads[0].bytes_per_second, 2.0e6);
    }

    /** @brief Tests that a transfer of one chunk measures no bandwidth. */
    TEST_F(Small_WorkerDirectory, ATransferOfOneChunkMeasuresNothing)
    {
        ASSERT_TRUE(register_worker(K_FIRST, {}, 4, at(milliseconds(0))));

        directory_.note_output_chunk(K_FIRST, 4000, true, at(milliseconds(2)));

        PositionChooser chooser{std::nullopt};
        static_cast<void>(directory_.take_slot(chooser));
        ASSERT_EQ(chooser.loads.size(), 1u);
        EXPECT_DOUBLE_EQ(chooser.loads[0].bytes_per_second, 0.0);
    }

    /** @brief Tests that only a registered worker has an identity, and what it holds. */
    TEST_F(Small_WorkerDirectory, OnlyARegisteredWorkerHasAnIdentity)
    {
        EXPECT_FALSE(directory_.identity(K_FIRST).has_value()) << "a stranger";
        connect(K_FIRST, at(milliseconds(0)));
        EXPECT_FALSE(directory_.identity(K_FIRST).has_value()) << "a connected peer";
        ASSERT_TRUE(directory_.register_worker(K_FIRST, registration_with({}, 4),
                                               at(milliseconds(0))));

        const std::optional<WorkerIdentity> worker = directory_.identity(K_FIRST);

        ASSERT_TRUE(worker.has_value());
        EXPECT_EQ(worker->name, "worker");
        EXPECT_EQ(worker->endpoint, "10.0.0.1:7000");
        EXPECT_EQ(worker->build_id, "build-a");
        ASSERT_TRUE(directory_.remove_peer(K_FIRST).registered);
        EXPECT_FALSE(directory_.identity(K_FIRST).has_value()) << "a removed worker";
    }

    /** @brief Tests that a closed directory shows, counts and supports nothing. */
    TEST_F(Small_WorkerDirectory, AClosedDirectoryHasNoWorker)
    {
        ASSERT_TRUE(register_two_workers());

        directory_.close();

        std::vector<PeerID> listed;
        directory_.list_workers(listed);
        PositionChooser chooser{std::nullopt};
        static_cast<void>(directory_.take_slot(chooser));
        EXPECT_EQ(directory_.alive_count(), 0u);
        EXPECT_FALSE(directory_.supports(K_RARE_OPERATION));
        EXPECT_FALSE(directory_.supports(K_COMMON_OPERATION));
        EXPECT_TRUE(listed.empty());
        EXPECT_TRUE(chooser.ids.empty());
        EXPECT_TRUE(snapshot(at(milliseconds(1))).empty());
    }

    /** @brief Tests that a closed directory still lists each connected peer, worker or not. */
    TEST_F(Small_WorkerDirectory, AClosedDirectoryListsEveryConnectedPeer)
    {
        connect(K_THIRD, at(milliseconds(0)));
        ASSERT_TRUE(register_two_workers());
        directory_.close();

        std::vector<PeerID> listed;
        directory_.list_peers(listed);

        EXPECT_EQ(values_of(listed), (std::vector<std::uint32_t>{1, 2, 3}));
    }

    /** @brief Tests that no wait on a closed directory is met, not even one for no worker. */
    TEST_F(Small_WorkerDirectory, AClosedDirectoryReachesNoCount)
    {
        ASSERT_TRUE(register_two_workers());

        directory_.close();

        EXPECT_FALSE(directory_.wait_for_workers(2, milliseconds(0)));
        EXPECT_FALSE(directory_.wait_for_workers(0, milliseconds(0)));
    }

    /** @brief Tests that a peer that connects to a closed directory does not register. */
    TEST_F(Small_WorkerDirectory, AClosedDirectoryRegistersNoPeer)
    {
        directory_.close();

        EXPECT_FALSE(register_worker(K_THIRD, {K_COMMON_OPERATION}, 4, at(milliseconds(2))));
        EXPECT_EQ(directory_.alive_count(), 0u);
    }

    /** @brief Tests that closing twice and removing after it uncount a worker once. */
    TEST_F(Small_WorkerDirectory, CloseUncountsAWorkerOnceAndKeepsItsSession)
    {
        ASSERT_TRUE(register_two_workers());
        directory_.close();

        directory_.close();

        EXPECT_TRUE(directory_.remove_peer(K_FIRST).registered);
        EXPECT_EQ(directory_.alive_count(), 0u);
    }
} // namespace WorkerDirectoryTests
