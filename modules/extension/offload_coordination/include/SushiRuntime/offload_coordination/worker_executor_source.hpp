/**************************************************************************/
/* worker_executor_source.hpp                                             */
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
 * @file worker_executor_source.hpp
 * @brief Declares WorkerExecutorSource, which lists each device of each live worker as an executor of a plan.
 * @see modules/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/offload_coordination/worker_directory.hpp>
#include <SushiRuntime/partition_session/linked_executor_source.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        class SharedBuffers;

        /** @brief Holds the bandwidth a worker's link is priced at before any transfer measured it: 1 Gbit/s. */
        constexpr double K_UNMEASURED_LINK_BYTES_PER_SECOND = 1.25e8;

        /** @brief Holds the first pool id of a worker's device; this machine's pools sit far below it. */
        constexpr std::uint32_t K_WORKER_POOL_BASE = 0x80000000U;

        /**
         * @brief Lists every device of every alive worker that runs parts as an executor reached through a link.
         *
         * An entry names WorkerDevice{worker id, device key}, the pool K_WORKER_POOL_BASE + 256 * worker + index,
         * no copy path, a MeasuredLink of half the worker's round trip and its measured bandwidth
         * (K_UNMEASURED_LINK_BYTES_PER_SECOND before one), and profile_of() the device (device_profile_wire.hpp).
         */
        class SUSHIRUNTIME_API WorkerExecutorSource final : public Internal::Coherence::LinkedExecutorSource
        {
            public:
                /** @brief Builds the source over @p directory and @p buffers, which must outlive it. */
                WorkerExecutorSource(const WorkerDirectory& directory, const SharedBuffers& buffers) noexcept;

                [[nodiscard]] std::vector<Internal::Coherence::PartitionDevice> linked_executors() const override;

                /** @brief Returns whether buffer is shared with the workers; every worker knows the same buffers. */
                [[nodiscard]] bool knows(GlobalHandle buffer) const override;

                /** @brief Returns WorkerDirectory::device_generation(). */
                [[nodiscard]] std::uint64_t generation() const noexcept override;

            private:
                /// @brief The master's directory of workers.
                const WorkerDirectory* directory_;

                /// @brief The buffers a worker may pull.
                const SharedBuffers* buffers_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
