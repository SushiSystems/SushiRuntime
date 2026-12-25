/**************************************************************************/
/* local_worker.hpp                                                       */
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
 * @file local_worker.hpp
 * @brief Declares LocalWorker, a real worker with a runtime of its own.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <chrono>
#include <memory>
#include <utility>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/worker_agent.hpp>
#include <SushiRuntime/distributed/worker_statistics.hpp>

namespace DistributedTests
{
    using namespace SushiRuntime;
    using namespace SushiRuntime::Distributed;

    /**
     * @brief Runs one real worker: its own runtime and the agent that serves a transport.
     */
    class LocalWorker final
    {
        public:
            /** @brief Builds the worker; nothing runs until start(). */
            LocalWorker(std::shared_ptr<Transport> transport, sushi_ptr<KernelRegistry> kernels,
                        WorkerAgentOptions options = WorkerAgentOptions())
                : agent_(runtime_, std::move(transport), std::move(kernels), std::move(options))
            {

            }

            /** @brief Starts the agent and returns whether its transport started. */
            [[nodiscard]] bool start()
            {
                return agent_.start().is_ok();
            }

            /** @brief Stops the agent. */
            void stop() noexcept
            {
                agent_.stop();
            }

            /** @brief Returns how the agent ended, or Running when @p limit passed first. */
            [[nodiscard]] WorkerEnd wait_for_end(std::chrono::milliseconds limit)
            {
                return agent_.wait_for_end(limit);
            }

            /** @brief Returns the agent's counters. */
            [[nodiscard]] WorkerStatistics statistics() const noexcept
            {
                return agent_.statistics();
            }

        private:
            /// @brief The worker's host runtime; declared before the agent, so it outlives it.
            Runtime runtime_ = Runtime::create_host().value();

            /// @brief The agent under test.
            WorkerAgent agent_;
    };
} // namespace DistributedTests
