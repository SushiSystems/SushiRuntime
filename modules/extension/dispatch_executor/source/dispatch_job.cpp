/**************************************************************************/
/* dispatch_job.cpp                                                       */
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
 * @file dispatch_job.cpp
 * @brief Implements DispatchEntry: the run of one kernel and the copy of its outputs.
 * @author Mustafa Garip
 * @see modules/extension/dispatch_executor/README.md
 */

#include <SushiRuntime/dispatch_executor/dispatch_job.hpp>

#include <cstddef>
#include <cstdint>
#include <exception>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/sycl/event_wait.hpp>

#include "dispatch_options.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        namespace
        {
            /** @brief Returns the view of each lease, in order. */
            [[nodiscard]] std::vector<BufferView> views_of(const std::vector<CacheLease>& leases)
            {
                std::vector<BufferView> views;
                views.reserve(leases.size());
                for (const CacheLease& lease : leases)
                    views.push_back(lease.view());
                return views;
            }

            /**
             * @brief Returns the bytes of an output a task sends: its whole size, or the runs its
             *        part wrote.
             */
            [[nodiscard]] ByteRuns runs_to_send(const Wire::TaskDispatchMessage& dispatch,
                                                std::size_t output)
            {
                if (!dispatch.runs_whole())
                    return dispatch.part_outputs[output].runs;
                const std::uint64_t size = dispatch.outputs[output].size_bytes;
                return ByteRuns{0, size, size, 1};
            }

            /**
             * @brief Copies each output of an entry so the stream sends what the kernel left.
             * @return Nothing, or why an output could not be copied.
             */
            [[nodiscard]] Result<void> copy_outputs(DispatchEntry& entry)
            {
                entry.copies.resize(entry.pinned.outputs.size());
                for (std::size_t index = 0; index < entry.copies.size(); ++index)
                {
                    OutputCopy& copy = entry.copies[index];
                    copy.runs = runs_to_send(entry.job.dispatch, index);
                    if (copy.runs.run_count == 0)
                        continue;

                    // One copy over the gaps between the runs costs one trip to the device.
                    const std::size_t bytes = static_cast<std::size_t>(
                        copy.runs.run_start(copy.runs.run_count - 1) + copy.runs.run_length -
                        copy.runs.start);
                    copy.bytes.reset(new std::byte[bytes]);
                    Result<void> read = entry.pinned.outputs[index].read(
                        copy.runs.start, SushiRuntime::span<std::byte>(copy.bytes.get(), bytes));
                    if (!read)
                        return read;
                }
                return {};
            }

            /** @brief Copies the outputs of a kernel that ended and records how the task went. */
            void finish(DispatchEntry& entry)
            {
                const Result<void> copied = copy_outputs(entry);
                if (!copied)
                {
                    entry.failure = "an output could not be copied: " + copied.error().message;
                    return;
                }
                entry.ran = true;
            }
        } // namespace

        DispatchEntry::DispatchEntry(DispatchJob queued, std::unique_ptr<const DispatchRun> form,
                                     PinnedOperands operands)
            : job(std::move(queued)), run(std::move(form)), pinned(std::move(operands)),
              inputs(views_of(pinned.inputs)), outputs(views_of(pinned.outputs))
        {

        }

        void DispatchEntry::execute(sycl::queue& queue,
                                    const std::vector<sycl::event>& dependencies) noexcept
        {
            try
            {
                Result<sycl::event> submitted = run->submit(*this, queue, dependencies);
                if (!submitted)
                {
                    failure = submitted.error().message;
                    return;
                }
                Internal::SYCL::wait_and_throw(submitted.value());
                finish(*this);
            }
            catch (const std::exception& error)
            {
                failure = error.what();
            }
            catch (...)
            {
                failure = "unknown exception";
            }
        }

        void DispatchEntry::execute_host() noexcept
        {
            try
            {
                (*host_kernel)(SushiRuntime::span<const BufferView>(inputs.data(), inputs.size()),
                               SushiRuntime::span<const BufferView>(outputs.data(), outputs.size()),
                               options_of(job.dispatch));
                finish(*this);
            }
            catch (const std::exception& error)
            {
                failure = error.what();
            }
            catch (...)
            {
                failure = "unknown exception";
            }
        }

    } // namespace Distributed
} // namespace SushiRuntime
