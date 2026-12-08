/**************************************************************************/
/* queue_part_runner.cpp                                                  */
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
 * @file queue_part_runner.cpp
 * @brief Defines QueuePartRunner.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/task/queue_part_runner.hpp>

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/error.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        namespace
        {
            /** @brief Returns @p pointers bound on @p device, or no operand for a node with none. */
            [[nodiscard]] BoundOperands bound_on(KernelPointers* pointers, std::size_t device)
            {
                if (pointers == nullptr)
                    return BoundOperands();
                pointers->bind(device);
                return pointers->operands();
            }

            /** @brief Returns the local queue index of @p executor, or InvalidArgument naming the worker device. */
            [[nodiscard]] Result<std::size_t> local_queue_of(const PartExecutor& executor)
            {
                if (const LocalQueue* local = executor.local())
                    return local->index;
                const WorkerDevice* remote = executor.worker();
                return make_error(Error{ErrorCode::InvalidArgument,
                                        "a part was placed on device " + to_text(remote->device) + " of worker " +
                                            std::to_string(remote->worker) +
                                            ", which this dispatch cannot reach; place it on a local queue."});
            }
        } // namespace

        QueuePartRunner::QueuePartRunner(const PartKernels& kernels, std::function<sycl::queue&(std::size_t)> queue_of)
            : kernels_(kernels), queue_of_(std::move(queue_of))
        {

        }

        Result<void> QueuePartRunner::reaches(const PartExecutor& executor) const
        {
            const Result<std::size_t> queue = local_queue_of(executor);
            if (!queue)
                return make_error(queue.error());
            return {};
        }

        Result<PartStart> QueuePartRunner::run(const PartOrder& order)
        {
            const Result<std::size_t> queue = local_queue_of(order.executor);
            if (!queue)
                return make_error(queue.error());
            sycl::queue& on = queue_of_(queue.value());
            Result<sycl::event> submitted = kernels_.submit(order.operation, order.parameters, order.part, on,
                                                            order.dependencies, bound_on(order.pointers, queue.value()));
            if (!submitted)
                return make_error(std::move(submitted.error()));
            const sycl::context context = on.get_context();
            if (std::find(contexts_.begin(), contexts_.end(), context) == contexts_.end())
                contexts_.push_back(context);
            return PartStart::on_event(std::move(submitted.value()));
        }

        Result<sycl::event> QueuePartRunner::join(const PartExecutor& at, span<const sycl::event> events)
        {
            const Result<std::size_t> queue = local_queue_of(at);
            if (!queue)
                return make_error(queue.error());
            if (events.size() == 1)
                return events[0];
            const std::vector<sycl::event> after(events.begin(), events.end());
            sycl::queue& join_queue = queue_of_(queue.value());
#if defined(SYCL_EXT_ONEAPI_ENQUEUE_BARRIER)
            const sycl::context context = join_queue.get_context();
            const bool one_context = std::all_of(contexts_.begin(), contexts_.end(),
                                                 [&context](const sycl::context& ran) { return ran == context; });
            // A barrier holds no host thread, so held host work cannot starve it; it takes one context's events.
            if (one_context)
                return join_queue.ext_oneapi_submit_barrier(after);
#endif
            return join_queue.submit([&after](sycl::handler& handler)
            {
                handler.depends_on(after);
#if defined(__ACPP__) || defined(__HIPSYCL__)
                handler.AdaptiveCpp_enqueue_custom_operation([](auto&&) {});
#else
                handler.host_task([]() {});
#endif
            });
        }
    } // namespace Internal::Graph
} // namespace SushiRuntime
