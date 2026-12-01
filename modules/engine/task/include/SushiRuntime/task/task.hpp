/**************************************************************************/
/* task.hpp                                                               */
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
 * @file task.hpp
 * @brief Declares Task, the unit the scheduler dispatches.
 * @author Mustafa Garip
 * @see modules/engine/scheduler/README.md
 */

#pragma once

#include <optional>
#include <vector>
#include <sycl/sycl.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/core/ref_counted.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/task/ready_sink.hpp>

namespace SushiRuntime
{
    namespace Internal::Scheduler
    {
        /**
         * @brief Interface for tasks that can be split for load balancing.
         */
        class SR_TYPE_API Task : public RefCounted
        {
        public:
            enum class ExecutionMode { Kernel, Host };

            /** @brief Default constructor. */
            Task() = default;

            /**
             * @brief Returns the label a failure report names this task by.
             * @return A string that outlives the task; "unnamed_task" unless a derived type
             *         holds a label of its own.
             */
            virtual const char* name() const noexcept { return "unnamed_task"; }

            /**
             * @brief Returns the execution mode of this task.
             * @return ExecutionMode::Kernel by default.
             */
            virtual ExecutionMode execution_mode() const { return ExecutionMode::Kernel; }

            /**
             * @brief Indicates whether the task is a graph node managed by the DAG layer.
             *
             * This gives the scheduler a safe way to distinguish graph nodes from other
             * task types without relying on unchecked casts.
             */
            virtual bool is_graph_node() const noexcept { return false; }

            /**
             * @brief Releases whatever this task's completion unblocked.
             * @param sink Receives each task this completion made runnable.
             * @see modules/engine/scheduler/README.md
             */
            virtual void on_complete(ReadySink& /*sink*/)
            {

            }

            
            /**
             * @brief Main execution logic for the task (Kernel Mode).
             * @param h SYCL handler to submit work.
             */
            virtual void execute(sycl::handler& /*h*/)
            {

            }

            /**
             * @brief Main execution logic for the task (Host Mode).
             * @param queue SYCL queue to submit work to.
             * @param dependencies List of event dependencies.
             * @return sycl::event The event returned by the library call.
             */
            virtual sycl::event execute_host(sycl::queue& /*queue*/,
                                             const std::vector<sycl::event>& /*dependencies*/)
            {
                return {};
            }

            /**
             * @brief Runs the host body and returns its failure as a status.
             *
             * The default wraps execute_host(); a task whose body can fail overrides it.
             * @param queue SYCL queue to submit work to.
             * @param dependencies List of event dependencies.
             * @return The body's event, or the error the run fails with.
             */
            virtual Result<sycl::event> execute_host_checked(sycl::queue& queue,
                                                             const std::vector<sycl::event>& dependencies)
            {
                return execute_host(queue, dependencies);
            }

            /**
             * @brief Returns whether this task submits SYCL device work and so needs a queue.
             * @see modules/engine/scheduler/README.md
             */
            virtual bool submits_device_work() const noexcept { return true; }

            /**
             * @brief Native host execution: plain C++ run directly on the worker thread.
             *
             * Used only when submits_device_work() is false. The scheduler invokes
             * this without a queue and reports an empty event, so completion flows
             * through the same successor-release path as any other task. Default is a
             * no-op for task types that never opt into the native path.
             */
            virtual void execute_native()
            {

            }

            /**
             * @brief Splits the task into two. Returns the new task part.
             * @return optional sushi_ptr to the new task part.
             */
            virtual std::optional<sushi_ptr<Task>> split() = 0;

            /**
             * @brief Determines if the task is still large enough to be split.
             * @return true if the task can be split.
             */
            virtual bool is_splittable() const = 0;
            
            /**
             * @brief Returns the priority of the task. Higher value = higher priority.
             * @return int 0 by default.
             */
            virtual int priority() const noexcept { return 0; }
            
            virtual ~Task() = default;
        };

    } // namespace Scheduler
} // namespace SushiRuntime
