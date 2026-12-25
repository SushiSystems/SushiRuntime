/**************************************************************************/
/* test_worker_main.cpp                                                   */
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
 * @file test_worker_main.cpp
 * @brief Tests the worker's option parser, its stop flag and each exit code of a worker.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <condition_variable>
#include <csignal>
#include <cstddef>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <system_error>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/tcp_transport.hpp>
#include <SushiRuntime/distributed/worker_main.hpp>
#include <SushiRuntime/frame_transport/frame_sending.hpp>
#include <SushiRuntime/network_socket/listener.hpp>
#include <SushiRuntime/network_socket/socket.hpp>
#include <SushiRuntime/transport/endpoint.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include "foreign_bytes.hpp"
#include "raw_peer.hpp"

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed;

namespace
{
    /** @brief Bounds every wait on a condition, so a broken worker fails a test and hangs none. */
    constexpr std::chrono::seconds K_WAIT{60};

    /** @brief Writes a file in a temporary folder of the running test and removes the folder when destroyed. */
    class ScratchFile final
    {
        public:
            /** @brief Writes @p size bytes to a file called @p name in the test's temporary folder. */
            ScratchFile(const std::string& name, std::size_t size)
                : folder_(std::filesystem::temp_directory_path() / "sushiruntime_tests" /
                          (std::string(::testing::UnitTest::GetInstance()->current_test_info()->test_suite_name()) +
                           "_" + ::testing::UnitTest::GetInstance()->current_test_info()->name())),
                  path_(folder_ / name)
            {
                std::filesystem::create_directories(folder_);
                std::ofstream stream(path_, std::ios::binary | std::ios::trunc);
                const std::vector<char> bytes(size, 'k');
                stream.write(bytes.data(), static_cast<std::streamsize>(bytes.size()));
            }

            /** @brief Removes the folder and the file in it. */
            ~ScratchFile()
            {
                std::error_code ignored;
                std::filesystem::remove_all(folder_, ignored);
            }

            ScratchFile(const ScratchFile&) = delete;
            ScratchFile& operator=(const ScratchFile&) = delete;
            ScratchFile(ScratchFile&&) = delete;
            ScratchFile& operator=(ScratchFile&&) = delete;

            /** @brief Returns where the file is. */
            const std::filesystem::path& path() const noexcept
            {
                return path_;
            }

        private:
            /** @brief Holds the temporary folder of the running test. */
            std::filesystem::path folder_;

            /** @brief Holds the absolute path of the file. */
            std::filesystem::path path_;
    };

    /** @brief Names what a fake master does with a worker that registers. */
    enum class MasterScript : std::uint8_t
    {
        Welcome,            /**< Welcomes the worker. */
        WelcomeThenClose,   /**< Welcomes the worker, then closes its connection. */
        WelcomeThenGoodbye, /**< Welcomes the worker, then says GOODBYE and closes nothing. */
    };

    /** @brief Plays the master's frames of one script over a master transport it starts. */
    class FakeMaster final : public TransportEvents
    {
        public:
            /**
             * @brief Starts a master endpoint and answers its workers.
             * @param transport Not null and not started.
             */
            FakeMaster(MasterScript script, std::shared_ptr<Transport> transport)
                : script_(script), transport_(std::move(transport))
            {
                started_ = transport_->start(*this);
            }

            /** @brief Stops the transport and joins its threads. */
            ~FakeMaster()
            {
                transport_->stop();
            }

            FakeMaster(const FakeMaster&) = delete;
            FakeMaster& operator=(const FakeMaster&) = delete;
            FakeMaster(FakeMaster&&) = delete;
            FakeMaster& operator=(FakeMaster&&) = delete;

            /** @brief Returns how the transport started. */
            const TransportResult& started() const noexcept
            {
                return started_;
            }

            /** @brief Waits until a welcomed worker has sent a HEARTBEAT, so it is registered. */
            bool wait_for_heartbeat()
            {
                std::unique_lock<std::mutex> lock(mutex_);
                return changed_.wait_for(lock, K_WAIT, [&] { return heartbeat_; });
            }

            /** @brief Waits until a worker has said GOODBYE. */
            bool wait_for_goodbye()
            {
                std::unique_lock<std::mutex> lock(mutex_);
                return changed_.wait_for(lock, K_WAIT, [&] { return goodbye_; });
            }

            /** @brief Does nothing; the script starts at REGISTER. */
            void on_peer_connected(PeerID, const PeerDescription&) override
            {

            }

            /** @brief Answers REGISTER as the script says; notes HEARTBEAT and GOODBYE. */
            void on_frame(PeerID peer, MessageType type, std::uint8_t,
                          span<const std::byte>) override
            {
                if (type == MessageType::Register)
                    answer_register(peer);
                else if (type == MessageType::Heartbeat)
                    note([&] { heartbeat_ = true; });
                else if (type == MessageType::Goodbye)
                    note([&] { goodbye_ = true; });
            }

            /** @brief Does nothing; the tests watch the worker's exit code. */
            void on_peer_lost(PeerID, const PeerLoss&) override
            {

            }

            /** @brief Does nothing; the tests watch the worker's exit code. */
            void on_peer_refused(const PeerRefusal&) override
            {

            }

            /** @brief Does nothing; a master transport never calls it. */
            void on_connect_abandoned(const std::string&) override
            {

            }

        private:
            /** @brief Changes a flag under the mutex and wakes the test. */
            template <typename Change>
            void note(Change change)
            {
                {
                    const std::lock_guard<std::mutex> lock(mutex_);
                    change();
                }
                changed_.notify_all();
            }

            /** @brief Welcomes the worker, then ends its connection as the script says. */
            void answer_register(PeerID peer)
            {
                Wire::WelcomeMessage welcome;
                welcome.worker_id = peer.value;
                welcome.session_id = 7;
                welcome.liveness_timeout_ms = 600000;
                welcome.ping_interval_ms = 250;
                welcome.chunk_bytes = 262144;
                EXPECT_EQ(send_message(*transport_, peer, welcome), SendStatus::Queued);

                if (script_ == MasterScript::WelcomeThenClose)
                    transport_->close_peer(peer);
                else if (script_ == MasterScript::WelcomeThenGoodbye)
                    say_goodbye(peer);
            }

            /** @brief Says GOODBYE as a master that detaches its cluster. */
            void say_goodbye(PeerID peer)
            {
                Wire::GoodbyeMessage goodbye;
                goodbye.reason = Wire::GoodbyeReason::Detach;
                EXPECT_EQ(send_message(*transport_, peer, goodbye), SendStatus::Queued);
            }

            /// @brief What the master does with a worker.
            MasterScript script_;

            /// @brief The master endpoint.
            std::shared_ptr<Transport> transport_;

            /// @brief How the transport started.
            TransportResult started_;

            /// @brief Guards the two flags below.
            std::mutex mutex_;

            /// @brief Wakes a test that waits for a flag.
            std::condition_variable changed_;

            /// @brief Whether a HEARTBEAT arrived.
            bool heartbeat_ = false;

            /// @brief Whether GOODBYE arrived.
            bool goodbye_ = false;
    };

    /** @brief Holds the connect timeout of a worker whose master is never started. */
    constexpr std::chrono::seconds K_NO_MASTER_TIMEOUT{1};

    /** @brief Holds a connect timeout no test of a started master reaches. */
    constexpr std::chrono::seconds K_MASTER_TIMEOUT{20};

    /** @brief Returns the options of a worker that joins a master on loopback without a secret. */
    WorkerOptions options_for(const Endpoint& master,
                              std::chrono::seconds connect_timeout = K_MASTER_TIMEOUT)
    {
        WorkerOptions options;
        options.master = master;
        options.name = "test-worker";
        options.connect_timeout = connect_timeout;
        options.reconnect = false;
        return options;
    }

    /**
     * @brief Runs run_worker() against a master endpoint on a thread of its own.
     *
     * The worker joins without a secret and does not reconnect, so it ends when its master
     * refuses it or goes away. The destructor stops the master first, so a test that fails
     * early still joins the thread.
     */
    class ServedWorker final
    {
        public:
            /**
             * @brief Starts the worker.
             * @param master The endpoint the worker connects to.
             * @param master_transport The master's transport, stopped by the destructor; may be
             *        null when no master is started.
             */
            ServedWorker(const Endpoint& master, std::chrono::seconds connect_timeout,
                         std::shared_ptr<Transport> master_transport = nullptr)
                : master_transport_(std::move(master_transport)),
                  exit_code_(std::async(std::launch::async,
                                        [options = options_for(master, connect_timeout)]
                                        {
                                            return run_worker(options,
                                                              make_sushi<KernelRegistry>());
                                        }))
            {

            }

            /** @brief Stops the master; the future then waits for the worker's thread. */
            ~ServedWorker()
            {
                if (master_transport_ != nullptr)
                    master_transport_->stop();
            }

            ServedWorker(const ServedWorker&) = delete;
            ServedWorker& operator=(const ServedWorker&) = delete;
            ServedWorker(ServedWorker&&) = delete;
            ServedWorker& operator=(ServedWorker&&) = delete;

            /**
             * @brief Raises SIGINT, the first signal a worker process serves.
             *
             * Called only while run_worker() runs, so its handler, not the default, receives it.
             */
            static void request_stop() noexcept
            {
                std::raise(SIGINT);
            }

            /** @brief Returns the exit code run_worker() gave, or nothing after K_WAIT. */
            std::optional<WorkerExitCode> exit_code()
            {
                if (exit_code_.wait_for(K_WAIT) != std::future_status::ready)
                    return std::nullopt;
                return static_cast<WorkerExitCode>(exit_code_.get());
            }

        private:
            /// @brief The master's transport, or null.
            std::shared_ptr<Transport> master_transport_;

            /// @brief The exit code of the worker's thread; declared last, so it ends first.
            std::future<int> exit_code_;
    };
} // namespace

/** @brief Tests that a secret file that does not exist exits 1 and names the file. */
TEST(Medium_WorkerMainTest, UnreadableSecretFileExitsOne)
{
    WorkerOptions options = options_for(Endpoint{"127.0.0.1", 1});
    options.secret_file = "sr_test_worker_secret_that_is_not_there.key";

    testing::internal::CaptureStderr();
    const int exit_code = run_worker(options, make_sushi<KernelRegistry>());
    const std::string line = testing::internal::GetCapturedStderr();

    EXPECT_EQ(exit_code, static_cast<int>(WorkerExitCode::BadArguments));
    EXPECT_NE(line.find("sr_test_worker_secret_that_is_not_there.key"), std::string::npos)
        << line;
}

/** @brief Tests that a secret file of 31 bytes exits 1 and names the length it needs. */
TEST(Medium_WorkerMainTest, ShortSecretFileExitsOne)
{
    const ScratchFile file("sr_test_worker_secret_short.key", 31);
    WorkerOptions options = options_for(Endpoint{"127.0.0.1", 1});
    options.secret_file = file.path();

    testing::internal::CaptureStderr();
    const int exit_code = run_worker(options, make_sushi<KernelRegistry>());
    const std::string line = testing::internal::GetCapturedStderr();

    EXPECT_EQ(exit_code, static_cast<int>(WorkerExitCode::BadArguments));
    EXPECT_NE(line.find("31 bytes"), std::string::npos) << line;
    EXPECT_NE(line.find("at least 32"), std::string::npos) << line;
}

/** @brief Tests that a worker without a secret exits 1 for a master on another machine. */
TEST(Medium_WorkerMainTest, AMissingSecretForAnotherMachinesMasterExitsOne)
{
    // 192.0.2.0/24 is kept for documentation, so the address is no machine's.
    const WorkerOptions options = options_for(Endpoint{"192.0.2.1", 5555});

    EXPECT_EQ(run_worker(options, make_sushi<KernelRegistry>()),
              static_cast<int>(WorkerExitCode::BadArguments));
}

/** @brief Tests that a master without a port exits 1, as every option that rules the start out. */
TEST(Medium_WorkerMainTest, AMasterWithoutAPortExitsOne)
{
    const WorkerOptions options = options_for(Endpoint{"127.0.0.1", 0});

    EXPECT_EQ(run_worker(options, make_sushi<KernelRegistry>()),
              static_cast<int>(WorkerExitCode::BadArguments));
}

/** @brief Tests that a log level outside the seven names exits 1 and lists them. */
TEST(Medium_WorkerMainTest, UnknownLogLevelExitsOne)
{
    WorkerOptions options = options_for(Endpoint{"127.0.0.1", 1});
    options.log_level = "chatty";

    testing::internal::CaptureStderr();
    const int exit_code = run_worker(options, make_sushi<KernelRegistry>());
    const std::string line = testing::internal::GetCapturedStderr();

    EXPECT_EQ(exit_code, static_cast<int>(WorkerExitCode::BadArguments));
    EXPECT_NE(line.find("'chatty'"), std::string::npos) << line;
    EXPECT_NE(line.find("trace, debug, info, warn, error, fatal or off"), std::string::npos) << line;
}

/** @brief Tests that the command line overload prints the parser's line and exits 1. */
TEST(Medium_WorkerMainTest, BadFlagExitsOne)
{
    char program[] = "worker";
    char flag[] = "--frobnicate";
    char* arguments[] = {program, flag, nullptr};

    testing::internal::CaptureStderr();
    const int exit_code = run_worker(2, arguments, make_sushi<KernelRegistry>());
    const std::string line = testing::internal::GetCapturedStderr();

    EXPECT_EQ(exit_code, static_cast<int>(WorkerExitCode::BadArguments));
    EXPECT_NE(line.find("unknown argument '--frobnicate'"), std::string::npos) << line;
}

/** @brief Tests that `--version` prints the protocol version and exits 0. */
TEST(Medium_WorkerMainTest, VersionPrintsTheProtocolAndExitsZero)
{
    char program[] = "worker";
    char flag[] = "--version";
    char* arguments[] = {program, flag, nullptr};

    testing::internal::CaptureStdout();
    const int exit_code = run_worker(2, arguments, make_sushi<KernelRegistry>());
    const std::string line = testing::internal::GetCapturedStdout();

    EXPECT_EQ(exit_code, 0);
    EXPECT_NE(line.find("protocol v" + std::to_string(Wire::K_PROTOCOL_VERSION)),
              std::string::npos)
        << line;
    EXPECT_NE(line.find("build "), std::string::npos) << line;
}

/** @brief Tests that a registered worker stops in order when the stop flag is set: code 0. */
TEST(Medium_WorkerMainTest, SignalStopsWithExitZero)
{
    const std::shared_ptr<TCPTransport> listener = TCPTransport::make_master();
    FakeMaster master(MasterScript::Welcome, listener);
    ASSERT_TRUE(master.started().is_ok()) << master.started().message;
    ServedWorker worker(listener->local_endpoint(), K_MASTER_TIMEOUT, listener);

    ASSERT_TRUE(master.wait_for_heartbeat());
    worker.request_stop();

    const std::optional<WorkerExitCode> exit_code = worker.exit_code();
    ASSERT_TRUE(exit_code.has_value());
    EXPECT_EQ(*exit_code, WorkerExitCode::StoppedBySignal);
    EXPECT_TRUE(master.wait_for_goodbye());
}

/** @brief Tests that a master with a secret the worker does not hold ends it with exit code 3. */
TEST(Medium_WorkerMainTest, AMasterWithAnotherSecretExitsThree)
{
    const std::vector<std::uint8_t> secret(32, std::uint8_t{0x5a});
    TCPMasterOptions options;
    options.secret = SharedSecret::from_bytes({secret.data(), secret.size()}).value();
    const std::shared_ptr<TCPTransport> listener = TCPTransport::make_master(std::move(options));
    FakeMaster master(MasterScript::Welcome, listener);
    ASSERT_TRUE(master.started().is_ok()) << master.started().message;
    ServedWorker worker(listener->local_endpoint(), K_MASTER_TIMEOUT, listener);

    const std::optional<WorkerExitCode> exit_code = worker.exit_code();
    ASSERT_TRUE(exit_code.has_value());
    EXPECT_EQ(*exit_code, WorkerExitCode::RejectedAuthentication);
}

/** @brief Tests that a master of another protocol version ends the worker with exit code 4. */
TEST(Medium_WorkerMainTest, AMasterOfAnotherVersionExitsFour)
{
    Listener listener;
    ASSERT_TRUE(listener.listen(Endpoint{"127.0.0.1", 0}, 1).is_ok());
    ServedWorker worker(listener.local_endpoint(), K_MASTER_TIMEOUT);
    Socket accepted;
    ASSERT_TRUE(listener.accept(accepted, K_WAIT).is_ok());
    Distributed::Test::RawPeer master(std::move(accepted));

    ASSERT_TRUE(master.write(Distributed::Test::frame_of_version(6, MessageType::Reject, 8)));

    const std::optional<WorkerExitCode> exit_code = worker.exit_code();
    ASSERT_TRUE(exit_code.has_value());
    EXPECT_EQ(*exit_code, WorkerExitCode::ProtocolMismatch);
}

/** @brief Tests that a master nobody listens for ends the worker with exit code 2. */
TEST(Medium_WorkerMainTest, MasterNotReachedExitsTwo)
{
    ServedWorker worker(Endpoint{"127.0.0.1", 1}, K_NO_MASTER_TIMEOUT);

    const std::optional<WorkerExitCode> exit_code = worker.exit_code();
    ASSERT_TRUE(exit_code.has_value());
    EXPECT_EQ(*exit_code, WorkerExitCode::MasterUnreachable);
}

/**
 * @brief Tests that a master that says GOODBYE ends a worker that does not reconnect with code 0.
 *
 * Such a worker returned 5 after every run that had gone well.
 */
TEST(Medium_WorkerMainTest, Regression_AMasterThatLeavesInOrderExitsZero)
{
    const std::shared_ptr<TCPTransport> listener = TCPTransport::make_master();
    FakeMaster master(MasterScript::WelcomeThenGoodbye, listener);
    ASSERT_TRUE(master.started().is_ok()) << master.started().message;
    ServedWorker worker(listener->local_endpoint(), K_MASTER_TIMEOUT, listener);

    const std::optional<WorkerExitCode> exit_code = worker.exit_code();
    ASSERT_TRUE(exit_code.has_value());
    EXPECT_EQ(*exit_code, WorkerExitCode::MasterLeft);
}

/** @brief Tests that losing the master with reconnecting off ends the worker with exit code 5. */
TEST(Medium_WorkerMainTest, MasterLostWithoutReconnectExitsFive)
{
    const std::shared_ptr<TCPTransport> listener = TCPTransport::make_master();
    FakeMaster master(MasterScript::WelcomeThenClose, listener);
    ASSERT_TRUE(master.started().is_ok()) << master.started().message;
    ServedWorker worker(listener->local_endpoint(), K_MASTER_TIMEOUT, listener);

    const std::optional<WorkerExitCode> exit_code = worker.exit_code();
    ASSERT_TRUE(exit_code.has_value());
    EXPECT_EQ(*exit_code, WorkerExitCode::MasterLost);
}
