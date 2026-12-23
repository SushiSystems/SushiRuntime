/**************************************************************************/
/* linked_executor_source.hpp                                             */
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
 * @file linked_executor_source.hpp
 * @brief Declares LinkedExecutorSource, which says what executors a link reaches and which buffers they know.
 * @see modules/engine/partition_session/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/partitioning/partition_problem.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /**
         * @brief Lists the executors of other machines a plan may cut parts onto, as the partitioner reads them.
         *
         * Each entry names a WorkerDevice, a pool no device of this machine uses, the link that reaches it and
         * the profile that prices it. The list holds the executors live when it is asked; it may change between
         * two calls. Any thread may call it.
         */
        class SUSHIRUNTIME_API LinkedExecutorSource
        {
            public:
                /** @brief Destroys the source through the pointer its owner holds. */
                virtual ~LinkedExecutorSource() = default;

                /** @brief Returns the executors live now; empty when none is. */
                [[nodiscard]] virtual std::vector<PartitionDevice> linked_executors() const = 0;

                /** @brief Returns whether the listed executors know buffer, so a part that touches it can run there. */
                [[nodiscard]] virtual bool knows(GlobalHandle buffer) const = 0;

                /**
                 * @brief Returns a number that is another one once linked_executors() may list others.
                 *
                 * It is read before every run of a graph, so it takes no lock.
                 */
                [[nodiscard]] virtual std::uint64_t generation() const noexcept = 0;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
