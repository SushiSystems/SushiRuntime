/**************************************************************************/
/* part_runner.hpp                                                        */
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
 * @file part_runner.hpp
 * @brief Declares PartOrder and PartRunner, the port that runs one command of a split node on its executor.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>
#include <optional>
#include <utility>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/machine/part_executor.hpp>
#include <SushiRuntime/machine/split_part.hpp>
#include <SushiRuntime/task/kernel_pointers.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;

        /** @brief Holds one command of a split node: an operation over a range, on an executor, after events. */
        struct PartOrder
        {
            PartExecutor executor;                  /**< Where the command runs. */
            OperationID operation;                  /**< The part's operation, or the join's fold. */
            span<const std::uint64_t> parameters;   /**< The node's parameters; borrowed for the call. */
            SplitPart part;                         /**< The range the command covers. */
            span<const sycl::event> dependencies;   /**< Events the command runs after; borrowed for the call. */
            KernelPointers* pointers = nullptr;     /**< The node's pointers; null for a node with no operand. */
            Node* node = nullptr;                   /**< The node the command belongs to; null outside a graph. */
        };

        /**
         * @brief Holds how a started command ends: through its event on this machine, or as a share the node's
         *        SplitProgress counts, which the runner ends through a PartSink.
         */
        class PartStart
        {
            public:
                /** @brief Returns a start that ends with @p event. */
                [[nodiscard]] static PartStart on_event(sycl::event event)
                {
                    PartStart start;
                    start.event_ = std::move(event);
                    return start;
                }

                /** @brief Returns a start whose end the node's SplitProgress counts. */
                [[nodiscard]] static PartStart counted() noexcept
                {
                    return PartStart();
                }

                /** @brief Returns the command's event, or null for a counted start. */
                [[nodiscard]] const sycl::event* event() const noexcept
                {
                    return event_ ? &*event_ : nullptr;
                }

            private:
                /** @brief Builds a counted start. */
                PartStart() = default;

                /// @brief The command's event; none for a counted start.
                std::optional<sycl::event> event_;
        };

        /**
         * @brief Runs the commands of a split node on their executors; dispatch_split() reaches executors only here.
         * @see modules/engine/task/README.md
         */
        class PartRunner
        {
            public:
                /** @brief Destroys the runner through the interface. */
                virtual ~PartRunner() = default;

                /**
                 * @brief Returns nothing when run() can reach @p executor, else InvalidArgument naming it.
                 *
                 * dispatch_split() asks for every part before it submits one, so a node it cannot run starts nothing.
                 */
                [[nodiscard]] virtual Result<void> reaches(const PartExecutor& executor) const = 0;

                /** @brief Starts @p order on its executor without waiting, and returns how the command ends. */
                [[nodiscard]] virtual Result<PartStart> run(const PartOrder& order) = 0;

                /** @brief Returns one event that completes when every one of @p events has, put on @p at. */
                [[nodiscard]] virtual Result<sycl::event> join(const PartExecutor& at, span<const sycl::event> events) = 0;
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
