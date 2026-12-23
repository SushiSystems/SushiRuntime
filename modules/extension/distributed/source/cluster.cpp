/**************************************************************************/
/* cluster.cpp                                                            */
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
 * @file cluster.cpp
 * @brief Builds a distributed master on a runtime context and removes it in order.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#include <SushiRuntime/distributed/cluster.hpp>

#include <array>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <memory>
#include <optional>
#include <string>
#include <utility>

#include <SushiLog/text/text_format.hpp>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/distributed/distributed_log_category.hpp>
#include <SushiRuntime/memory/usm_allocator.hpp>
#include <SushiRuntime/memory/usm_host_access.hpp>
#include <SushiRuntime/task/offload_coordinator.hpp>
#include <SushiRuntime/task/usm_placement_memory.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/partition_session/partition_sessions.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/link_security/random_octets.hpp>
#include <SushiRuntime/buffer_exchange/shared_buffers.hpp>

#include "distributed_coordinator.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Reports whether a run is in flight on a context; one atomic load. */
            [[nodiscard]] bool has_run_in_flight(Internal::Execution::RuntimeContext& context)
            {
                return context.execution_engine().run_in_progress();
            }

            /**
             * @brief Stops the coordinator a context holds and removes it from the allocator
             *        and the scheduler.
             * @pre No run is in flight on @p context.
             */
            void release_installed(Internal::Execution::RuntimeContext& context)
            {
                if (Internal::Graph::OffloadCoordinator* installed = context.offload())
                    installed->stop();

                // The directory and the sessions forget the coordinator before the context can destroy it.
                context.handle_ports().retirement.set_retire_observer(nullptr);
                context.partitioning().set_linked_executors(nullptr);
                context.install_remote_parts(nullptr);
                context.install_offload(nullptr);
            }

            /** @brief Logs why a call is refused and returns the reason under a code. */
            ErrorWrapper<Error> refusal(std::string message,
                                        ErrorCode code = ErrorCode::InvalidState)
            {
                SR_LOG_ERROR(K_DISTRIBUTED_LOG_CATEGORY, "{}", message);
                return make_error(Error{code, std::move(message)});
            }

            /**
             * @brief Refuses a liveness or registration timeout a monitor pass would already
             *        count as expired.
             * @param call The public call the value came through, for the message.
             * @param option The option's name, for the message.
             * @return Nothing, or InvalidState when @p value is below K_MINIMUM_TIMEOUT.
             */
            Result<void> check_timeout(const char* call, const char* option,
                                       std::chrono::milliseconds value)
            {
                if (value < K_MINIMUM_TIMEOUT)
                    return refusal(SushiLog::format_text(
                        "{}: {} is {} ms; the smallest value allowed is {} ms.", call, option,
                        value.count(), K_MINIMUM_TIMEOUT.count()));
                return {};
            }

            /**
             * @brief Refuses options a master cannot be attached with.
             * @return Nothing, or InvalidState naming the option and the value that is allowed.
             */
            Result<void> check_options(const ClusterOptions& options)
            {
                Result<void> checked = check_timeout(
                    "Cluster::attach", "ClusterOptions::liveness_timeout",
                    options.liveness_timeout);
                if (!checked)
                    return checked;
                checked = check_timeout("Cluster::attach", "ClusterOptions::registration_timeout",
                                        options.registration_timeout);
                if (!checked)
                    return checked;
                if (options.chunk_bytes < K_MINIMUM_CHUNK_BYTES ||
                    options.chunk_bytes > K_MAXIMUM_CHUNK_BYTES)
                    return refusal(SushiLog::format_text(
                        "Cluster::attach: ClusterOptions::chunk_bytes is {}; it must be "
                        "between {} and {}.",
                        options.chunk_bytes, K_MINIMUM_CHUNK_BYTES, K_MAXIMUM_CHUNK_BYTES));
                return {};
            }

            /** @brief Returns the session identifier of one master, drawn at random. */
            Result<std::uint64_t> draw_session_id()
            {
                std::array<std::uint8_t, sizeof(std::uint64_t)> octets{};
                const Result<void> drawn = draw_random_octets({octets.data(), octets.size()});
                if (!drawn)
                    return make_error(drawn.error());

                std::uint64_t session = 0;
                for (std::size_t index = 0; index < octets.size(); ++index)
                    session |= std::uint64_t{octets[index]} << (8 * index);
                return session;
            }
        } // namespace

        /**
         * @brief Holds one master: what reads and writes its runtime's memory, its shared buffers,
         *        its coordinator and where it is installed.
         * @see modules/extension/distributed/README.md
         */
        struct Cluster::State
        {
            class Attachment;

            /**
             * @brief Builds the ports over a runtime's memory, then the master that works on them.
             */
            State(Internal::Execution::RuntimeContext& runtime,
                  std::shared_ptr<Transport> transport, ClusterOptions options,
                  std::uint64_t session_id, NodeFacts master)
                : access(runtime.shared_memory()),
                  placement(runtime.memory(), runtime.handle_ports().residency_reader),
                  buffers(runtime.handle_ports().residency_reader, access,
                          runtime.devices().count()),
                  coordinator(buffers, placement, std::move(transport), std::move(options),
                              session_id, std::move(master))
            {

            }

            State(const State&) = delete;
            State& operator=(const State&) = delete;
            State(State&&) = delete;
            State& operator=(State&&) = delete;

            /** @brief Copies the buffers' bytes; keeps the runtime's allocator alive. */
            Internal::Memory::USMHostAccess access;

            /**
             * @brief Tells the device a node runs on; read only while a context holds the
             *        coordinator.
             */
            Internal::Graph::USMPlacementMemory placement;

            /** @brief Master-side buffer versions; copies through access. */
            SharedBuffers buffers;

            /** @brief The master; it uses the members above until its destructor returns. */
            DistributedCoordinator coordinator;

            /** @brief The context that holds the coordinator; null once it has released it. */
            Internal::Execution::RuntimeContext* context = nullptr;
        };

        /**
         * @brief Keeps a State alive while a context holds its coordinator, and records the
         *        release.
         * @see modules/extension/distributed/README.md
         */
        class Cluster::State::Attachment final
        {
            public:
                /** @brief Takes a share of the state whose coordinator a context will hold. */
                explicit Attachment(std::shared_ptr<State> state) noexcept
                    : state_(std::move(state))
                {

                }

                /** @brief Marks the state as released by its context. */
                ~Attachment()
                {
                    state_->context = nullptr;
                }

                Attachment(const Attachment&) = delete;
                Attachment& operator=(const Attachment&) = delete;
                Attachment(Attachment&&) = delete;
                Attachment& operator=(Attachment&&) = delete;

            private:
                /** @brief The state this attachment keeps alive. */
                std::shared_ptr<State> state_;
        };

        Cluster::Cluster(std::shared_ptr<State> state) noexcept
            : state_(std::move(state))
        {

        }

        Result<Cluster> Cluster::attach(Runtime& runtime, std::shared_ptr<Transport> transport,
                                        ClusterOptions options)
        {
            Internal::Execution::RuntimeContext& context =
                SushiRuntime::Internal::ContextAccess::context(runtime);
            SR_VERIFY(transport != nullptr,
                      "Cluster::attach: the transport is null; pass a master-side transport "
                      "that was never started.");

            if (!context.runs_offload())
                return refusal("Cluster::attach: the runtime is a host runtime, which sends no "
                               "node to a worker; attach to one Runtime::create() made. Nothing "
                               "was started or installed.",
                               ErrorCode::Unsupported);
            // The scheduler of a run in flight reads the coordinator this call would replace.
            if (has_run_in_flight(context))
                return refusal("Cluster::attach: a run is in flight on the runtime; wait for it "
                               "to return, then attach. Nothing was stopped or installed.");
            Result<void> checked = check_options(options);
            if (!checked)
                return make_error(std::move(checked.error()));
            Result<std::uint64_t> session_id = draw_session_id();
            if (!session_id)
                return make_error(std::move(session_id.error()));

            auto state = std::make_shared<State>(context, std::move(transport), std::move(options),
                                                 *session_id, runtime.topology());

            // The new master starts before the installed one is touched, so a failure costs nothing.
            state->coordinator.bind(context.offload_sink());
            const TransportResult started = state->coordinator.start();
            if (!started.is_ok())
            {
                state->coordinator.stop();
                return refusal("Cluster::attach: the master did not start: " + started.message +
                               (context.offload() != nullptr
                                    ? "; the cluster attached before stays installed."
                                    : "; nothing is installed on the runtime."));
            }

            release_installed(context);
            state->context = &context;
            context.handle_ports().retirement.set_retire_observer(&state->coordinator);

            auto attachment = std::make_shared<State::Attachment>(state);
            // While sharing is on, a plan may cut parts onto the devices of the alive workers.
            context.partitioning().set_linked_executors(std::shared_ptr<const Internal::Coherence::LinkedExecutorSource>(
                attachment, &state->coordinator.linked_executors()));
            // A part cut onto a worker's device goes out through the coordinator's runner.
            context.install_remote_parts(std::shared_ptr<Internal::Graph::RemotePartRunner>(
                attachment, &state->coordinator.part_runner()));
            context.install_offload(std::shared_ptr<Internal::Graph::OffloadCoordinator>(
                std::move(attachment), &state->coordinator));

            return Cluster(std::move(state));
        }

        void Cluster::detach()
        {
            // A non-null context still holds this state's coordinator.
            Internal::Execution::RuntimeContext* const context = state_->context;
            if (context == nullptr)
                return;

            if (!has_run_in_flight(*context))
            {
                release_installed(*context);
                return;
            }

            // The scheduler of the run in flight reads the installed coordinator until it returns.
            state_->coordinator.stop();
            SR_LOG_WARN(K_DISTRIBUTED_LOG_CATEGORY, "Cluster::detach: a run is in flight on the runtime; the master is "
                        "stopped and its tasks run locally, and it stays installed until "
                        "detach() or attach() is called after the run");
        }

        bool Cluster::wait_for_workers(std::size_t count, std::chrono::milliseconds timeout)
        {
            return state_->coordinator.wait_for_workers(count, timeout);
        }

        std::size_t Cluster::alive_workers() const
        {
            return state_->coordinator.statistics().alive_workers;
        }

        Result<void> Cluster::liveness_timeout(std::chrono::milliseconds timeout)
        {
            Result<void> checked = check_timeout("Cluster::liveness_timeout", "the timeout", timeout);
            if (!checked)
                return checked;
            state_->coordinator.set_liveness_timeout(timeout);
            return {};
        }

        Cluster& Cluster::task_deadline(std::chrono::milliseconds deadline)
        {
            state_->coordinator.set_task_deadline(deadline);
            return *this;
        }

        ClusterStatistics Cluster::statistics() const
        {
            return state_->coordinator.cluster_statistics();
        }

        std::uint64_t Cluster::offloaded() const
        {
            return state_->coordinator.statistics().offloaded;
        }

        std::uint64_t Cluster::declined() const
        {
            return state_->coordinator.statistics().declined;
        }

        std::uint64_t Cluster::redispatched() const
        {
            return state_->coordinator.statistics().redispatched;
        }

        std::uint64_t Cluster::stale_writebacks() const
        {
            return state_->coordinator.statistics().stale_writebacks;
        }

        bool Cluster::supports(OperationID op) const
        {
            return state_->coordinator.supports(op);
        }

        void Cluster::share(GlobalHandle handle, std::size_t bytes)
        {
            state_->coordinator.share(handle, bytes);
        }

        void Cluster::share_handle(const char* call, GlobalHandle handle, std::size_t bytes,
                                   Residency residency)
        {
            if (handle.is_null())
                return;
            SR_VERIFY(residency != Residency::Planned,
                      (std::string(call) +
                       ": the handle has Planned residency, and the runtime may move its memory "
                       "while a worker's bytes are copied; allocate the handle with "
                       "Residency::Shared, Residency::Device or Residency::Host.")
                          .c_str());
            share(handle, bytes);
        }

        void Cluster::bump_buffer(GlobalHandle handle)
        {
            state_->buffers.bump_handles(SushiRuntime::span<const GlobalHandle>(&handle, 1));
        }

        std::optional<BufferHandle> Cluster::buffer_handle(GlobalHandle handle) const
        {
            return state_->buffers.lookup(handle);
        }

    } // namespace Distributed
} // namespace SushiRuntime
