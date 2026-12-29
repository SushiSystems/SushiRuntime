/**************************************************************************/
/* graph_session.hpp                                                      */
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
 * @file graph_session.hpp
 * @brief Declares GraphSession, one runtime set up for one path and the graph a row runs on it.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/report/run_report.hpp>

#include "call_shape.hpp"
#include "memory_kind.hpp"
#include "recording_facts.hpp"
#include "replay_choice.hpp"
#include "runtime_path.hpp"
#include "workload_runner.hpp"

namespace GraphRuntimes
{
    /**
     * @brief Owns one runtime configured for one path, the graph a row records on it and the
     *        report of the last run; a failure to set up makes every run fail with its message.
     */
    class GraphSession
    {
        public:
            /**
             * @brief Creates the runtime for @p path on the devices of kind @p device alone, with
             *        arrays placed on the first of them as @p memory says.
             * @param replay What a replay asks of its recording; another path reads none of it.
             */
            GraphSession(RuntimePath path, MemoryKind memory, SushiRuntime::DeviceKind device,
                         const ReplayChoice& replay = {});

            /** @brief Returns whether the runtime and its graph exist and nothing has failed. */
            [[nodiscard]] bool is_ready() const noexcept;

            /**
             * @brief Allocates a buffer where the session's memory kind says and writes
             *        @p initial into it.
             * @return Nothing, with the failure recorded, when either step fails.
             */
            template <class T>
            [[nodiscard]] std::optional<SushiRuntime::Buffer<T>> filled_buffer(
                const std::vector<T>& initial)
            {
                return filled_buffer_in(residency_, initial);
            }

            /**
             * @brief Allocates a buffer in @p residency, whatever the session's memory kind says,
             *        and writes @p initial into it.
             * @return Nothing, with the failure recorded, when either step fails.
             */
            template <class T>
            [[nodiscard]] std::optional<SushiRuntime::Buffer<T>> filled_buffer_in(
                SushiRuntime::Residency residency, const std::vector<T>& initial)
            {
                if (!is_ready())
                    return std::nullopt;
                SushiRuntime::Result<SushiRuntime::Buffer<T>> made =
                    runtime_->buffer<T>(initial.size(), device_, residency);
                if (!made)
                {
                    fail(made.error().message);
                    return std::nullopt;
                }
                const SushiRuntime::span<const T> source(initial.data(), initial.size());
                SushiRuntime::Result<void> written =
                    made.value().write_range({0, initial.size()}, source);
                if (!written)
                {
                    fail(written.error().message);
                    return std::nullopt;
                }
                return std::move(made.value());
            }

            /**
             * @brief Reads @p range of @p buffer back to the host.
             * @return Nothing, with the failure recorded, when the read fails.
             */
            template <class T>
            [[nodiscard]] std::optional<std::vector<T>> read_back(
                const SushiRuntime::Buffer<T>& buffer, SushiRuntime::ElementRange range)
            {
                SushiRuntime::Result<std::vector<T>> read = buffer.read_range(range);
                if (!read)
                {
                    fail(read.error().message);
                    return std::nullopt;
                }
                return std::move(read.value());
            }

            /**
             * @brief Returns the graph rows record on.
             * @pre is_ready().
             */
            [[nodiscard]] SushiRuntime::Graph& graph() noexcept;

            /** @brief Runs @p steps steps in @p shape; Failed when a run reports an error. */
            [[nodiscard]] SampleStatus run(CallShape shape, std::size_t steps);

            /** @brief Records @p message as the failure, and keeps the first one recorded. */
            void fail(const std::string& message);

            /** @brief Returns the layer the last run took, by its name. */
            [[nodiscard]] std::string ran_path() const;

            /** @brief Returns what the last run's report says of the recording it replayed. */
            [[nodiscard]] RecordingFacts recording() const;

            /** @brief Returns the first failure recorded, or an empty string. */
            [[nodiscard]] const std::string& failure() const noexcept;

        private:
            /** @brief Runs @p steps steps with one wait at their end. */
            [[nodiscard]] SampleStatus run_steps(std::size_t steps);

            std::optional<SushiRuntime::Runtime> runtime_; /**< Empty when creation failed. */
            std::optional<SushiRuntime::Graph> graph_;     /**< The graph rows record on. */
            SushiRuntime::Residency residency_;            /**< Where buffers are placed. */
            SushiRuntime::DeviceIndex device_;             /**< The GPU every buffer lives on. */
            SushiRuntime::RunReport report_;               /**< The last run's report. */
            std::string failure_;                          /**< The first failure, or empty. */
    };
} // namespace GraphRuntimes
