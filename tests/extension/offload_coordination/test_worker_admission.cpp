/**************************************************************************/
/* test_worker_admission.cpp                                              */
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
 * @file test_worker_admission.cpp
 * @brief Tests WorkerAdmission: who registers, what WELCOME says and which frames pass.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

#include <SushiRuntime/offload_coordination/held_nodes.hpp>
#include <SushiRuntime/offload_coordination/worker_admission.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>

#include "offload_rig.hpp"
#include "support/worker_wire.hpp"

namespace OffloadTests
{
    using std::chrono::milliseconds;
    using TestSupport::WorkerWire::decode;

    namespace
    {
        /** @brief Names the session of the master in this file. */
        constexpr std::uint64_t K_SESSION = 77;

        /** @brief Holds the terms the master of this file gives its workers. */
        constexpr SessionTerms K_TERMS{milliseconds(4000), milliseconds(500), 8192};

        /** @brief Notes how many workers take tasks at the moment of each send. */
        class DirectoryWatch final : public Transport
        {
            public:
                /** @brief Builds a transport that reads a directory, which outlives it. */
                explicit DirectoryWatch(const WorkerDirectory& directory) noexcept
                    : directory_(directory)
                {

                }

                TransportResult start(TransportEvents&) override
                {
                    return {};
                }

                void stop() noexcept override
                {

                }

                SendStatus send(PeerID, MessageType, span<const std::byte>) override
                {
                    alive_at_send.push_back(directory_.alive_count());
                    return SendStatus::Queued;
                }

                SendStatus send_stream(PeerID, std::unique_ptr<FrameSource>) override
                {
                    return SendStatus::UnknownPeer;
                }

                void close_peer(PeerID) noexcept override
                {

                }

                TransportStatistics statistics() const noexcept override
                {
                    return {};
                }

                std::vector<std::size_t> alive_at_send; /**< One count per frame. */

            private:
                /// @brief The directory whose workers are counted.
                const WorkerDirectory& directory_;
        };
    } // namespace

    /** @brief Registers a peer that is connected and says who it is. */
    class Small_WorkerAdmission : public OffloadRig
    {
        protected:
            /** @brief Connects the peer that asks to become a worker. */
            void SetUp() override
            {
                OffloadRig::SetUp();
                stranger_ = connect_stranger();
            }

            /** @brief Returns the REGISTER of the stranger. */
            static Wire::WorkerRegistration registration()
            {
                Wire::WorkerRegistration message;
                message.build_id = "test-build";
                message.facts.name = K_SECOND_WORKER_NAME;
                message.operations = {K_KNOWN_OPERATION};
                message.max_jobs = 1;
                return message;
            }

            /** @brief Returns the frames of one type that reached the stranger. */
            std::vector<RecordedFrame> answers(MessageType type)
            {
                executor_->run_all();
                return second_events_.frames_of(type);
            }

            /** @brief Returns the messages admitted from a peer. */
            std::vector<MessageType> admitted_from(PeerID peer) const
            {
                std::vector<MessageType> admitted;
                for (int byte = K_FIRST_MESSAGE_TYPE; byte <= K_LAST_MESSAGE_TYPE; ++byte)
                {
                    const MessageType type = static_cast<MessageType>(byte);
                    if (admission_.admits(peer, type))
                        admitted.push_back(type);
                }
                return admitted;
            }

            /// @brief The master's name for the connection of the stranger.
            PeerID stranger_;

            /// @brief The unit under test.
            WorkerAdmission admission_{directory_, *master_, returned_, *clock_,
                                       []
                                       {
                                           return K_TERMS;
                                       },
                                       K_SESSION};
    };

    /** @brief Tests that REGISTER makes the peer a worker and tells it the terms in force. */
    TEST_F(Small_WorkerAdmission, ARegistrationMakesAWorkerAndTellsItTheTerms)
    {
        admission_.admit(stranger_, registration());

        EXPECT_EQ(directory_.alive_count(), 2u);
        const std::vector<RecordedFrame> frames = answers(MessageType::Welcome);
        ASSERT_EQ(frames.size(), 1u);
        const Wire::WelcomeMessage welcome = decode<Wire::WelcomeMessage>(frames[0]);
        EXPECT_EQ(welcome.worker_id, stranger_.value);
        EXPECT_EQ(welcome.session_id, K_SESSION);
        EXPECT_EQ(welcome.liveness_timeout_ms, 4000u);
        EXPECT_EQ(welcome.ping_interval_ms, 500u);
        EXPECT_EQ(welcome.chunk_bytes, 8192u);
    }

    /**
     * @brief Tests that a worker takes tasks only once its WELCOME was sent.
     *
     * A worker ignores a task that overtakes its WELCOME, and the master waited five seconds for it.
     */
    TEST_F(Small_WorkerAdmission, Regression_AWorkerTakesNoTaskBeforeItsWelcome)
    {
        DirectoryWatch transport(directory_);
        WorkerAdmission admission(directory_, transport, returned_, *clock_,
                                  []
                                  {
                                      return K_TERMS;
                                  },
                                  K_SESSION);

        admission.admit(stranger_, registration());

        EXPECT_EQ(transport.alive_at_send, std::vector<std::size_t>{1u});
        EXPECT_EQ(directory_.alive_count(), 2u);
    }

    /** @brief Tests that a node that waited for a worker is offered when one registers. */
    TEST_F(Small_WorkerAdmission, AWorkerThatRegistersGetsTheHeldNodesOffered)
    {
        returned_.bind(sink_);
        const sushi_ptr<Node> waiting = make_sushi<Node>();
        ASSERT_EQ(held_.hold(*waiting, std::chrono::steady_clock::time_point::max(),
                             held_.releases()),
                  HoldStatus::Held);

        admission_.admit(stranger_, registration());

        EXPECT_EQ(sink_.resubmitted(), std::vector<Node*>{waiting.get()});
    }

    /** @brief Tests that a worker whose WELCOME was lost gets it again and stays registered. */
    TEST_F(Small_WorkerAdmission, ASecondRegistrationIsAnsweredWithAnotherWelcome)
    {
        admission_.admit(stranger_, registration());

        admission_.admit(stranger_, registration());

        EXPECT_EQ(answers(MessageType::Welcome).size(), 2u);
        EXPECT_EQ(directory_.alive_count(), 2u);
    }

    /** @brief Tests that a peer that has not registered is heard for REGISTER and GOODBYE only. */
    TEST_F(Small_WorkerAdmission, OnlyRegisterAndGoodbyePassBeforeAWorkerRegisters)
    {
        EXPECT_EQ(admitted_from(stranger_),
                  (std::vector<MessageType>{MessageType::Goodbye, MessageType::Register}));

        admission_.admit(stranger_, registration());

        EXPECT_EQ(admitted_from(stranger_).size(), K_MESSAGE_TYPE_COUNT);
    }

    /** @brief Tests that no frame passes from a peer nobody knows or that is gone. */
    TEST_F(Small_WorkerAdmission, NothingPassesFromAPeerThatIsUnknownOrGone)
    {
        EXPECT_TRUE(admitted_from(PeerID{99}).empty());

        ASSERT_TRUE(directory_.remove_peer(stranger_).known);

        EXPECT_TRUE(admitted_from(stranger_).empty());
    }

    /** @brief Tests that an expected peer is known and has not registered. */
    TEST_F(Small_WorkerAdmission, AnExpectedPeerIsConnectedAndNotRegistered)
    {
        const PeerID newcomer{99};

        admission_.expect(newcomer, "test:newcomer");

        EXPECT_EQ(directory_.standing(newcomer), PeerStanding::Connected);
        EXPECT_EQ(directory_.alive_count(), 1u);
    }

    /** @brief Tests that a peer the directory forgot registers nobody and is not answered. */
    TEST_F(Small_WorkerAdmission, ARegistrationOfAPeerTheDirectoryForgotRegistersNobody)
    {
        ASSERT_TRUE(directory_.remove_peer(stranger_).known);

        admission_.admit(stranger_, registration());

        EXPECT_EQ(directory_.alive_count(), 1u);
        EXPECT_TRUE(answers(MessageType::Welcome).empty());
    }
} // namespace OffloadTests
