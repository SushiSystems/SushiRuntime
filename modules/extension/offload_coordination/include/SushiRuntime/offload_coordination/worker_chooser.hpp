/**************************************************************************/
/* worker_chooser.hpp                                                     */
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
 * @file worker_chooser.hpp
 * @brief Declares WorkerChooser, the port through which one more task or part finds its worker.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/cluster_load/offload_policy.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Shows a chooser one alive worker; valid during the call. */
        struct WorkerOffer
        {
            /** @brief Holds the worker's id, its load and its facts. */
            WorkerLoad load;

            /** @brief Views the operations it has a kernel for. */
            SushiRuntime::span<const OperationID> operations;

            /** @brief Counts the tasks and parts it takes at a time. */
            std::uint32_t max_jobs = 0;

            /** @brief Tells whether it is given parts. */
            bool runs_parts = true;

            /** @brief Returns whether one more task or part may go to it. */
            [[nodiscard]] bool has_room() const noexcept
            {
                return load.inflight < max_jobs;
            }

            /** @brief Returns whether it has a kernel for @p operation. */
            [[nodiscard]] bool runs(OperationID operation) const noexcept
            {
                return std::find(operations.begin(), operations.end(), operation) !=
                       operations.end();
            }
        };

        /**
         * @brief Chooses the worker of one more task or part.
         *
         * WorkerDirectory::take_slot() calls it under its mutex, so choose() returns quickly and
         * calls nothing of the directory; a call back deadlocks. Each way to choose is one
         * implementation.
         */
        class WorkerChooser
        {
            public:
                /** @brief Destroys the chooser. */
                virtual ~WorkerChooser() = default;

                /**
                 * @brief Chooses among the alive workers.
                 * @param offers The alive workers by rising id; valid during the call.
                 * @return The position of the chosen one in @p offers, or nothing.
                 */
                [[nodiscard]] virtual std::optional<std::size_t>
                choose(SushiRuntime::span<const WorkerOffer> offers) = 0;
        };
    } // namespace Distributed
} // namespace SushiRuntime
