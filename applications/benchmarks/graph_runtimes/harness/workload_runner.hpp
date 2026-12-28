/**************************************************************************/
/* workload_runner.hpp                                                    */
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
 * @file workload_runner.hpp
 * @brief Declares WorkloadRunner, one runtime's way of running one workload shape.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstdint>
#include <optional>
#include <string>

#include "recording_facts.hpp"

namespace GraphRuntimes
{
    /** @brief Says whether a sample ran to completion. */
    enum class SampleStatus : std::uint8_t
    {
        Completed, /**< Every step ran and the device finished. */
        Failed     /**< The runtime reported an error; failure() names it. */
    };

    /**
     * @brief Runs one workload shape on one runtime along one path; one type per runtime and
     *        workload, constructed with its inputs already on the device.
     */
    class WorkloadRunner
    {
        public:
            virtual ~WorkloadRunner() = default;

            /**
             * @brief Runs the shape's steps and returns when the device has finished them.
             * @return Failed when the runtime reports an error.
             */
            [[nodiscard]] virtual SampleStatus run_sample() = 0;

            /**
             * @brief Returns the microseconds of the part of the last sample this runner timed
             *        itself, or nothing when the clock around run_sample() times the sample.
             */
            [[nodiscard]] virtual std::optional<double> timed_micros() const = 0;

            /** @brief Reads the device output back and returns whether it equals the oracle. */
            [[nodiscard]] virtual bool output_is_expected() = 0;

            /** @brief Returns the path the last sample took, as the runtime reported it. */
            [[nodiscard]] virtual std::string ran_path() const = 0;

            /** @brief Returns what the runtime said of the recording the last sample replayed. */
            [[nodiscard]] virtual RecordingFacts recording() const = 0;

            /** @brief Returns what made the last call fail, or an empty string. */
            [[nodiscard]] virtual std::string failure() const = 0;
    };
} // namespace GraphRuntimes
