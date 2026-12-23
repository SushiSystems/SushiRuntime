/**************************************************************************/
/* recording_part_end.hpp                                                 */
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
 * @file recording_part_end.hpp
 * @brief Declares RecordingPartEnd, a PartEnd that keeps what each part ended with.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <utility>
#include <vector>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/pending_tasks/part_end.hpp>

namespace OffloadTests
{
    /** @brief Records the parts that completed, ran again and failed. */
    class RecordingPartEnd final : public SushiRuntime::Distributed::PartEnd
    {
        public:
            void complete(SushiRuntime::Internal::Graph::Node&) override
            {
                ++completed;
            }

            void rerun(SushiRuntime::Internal::Graph::Node&, std::size_t part) override
            {
                reruns.push_back(part);
            }

            void fail(SushiRuntime::Internal::Graph::Node&, SushiRuntime::Error error) override
            {
                errors.push_back(std::move(error));
            }

            std::size_t completed = 0;               /**< Parts that ended whole. */
            std::vector<std::size_t> reruns;         /**< Parts to run on the master, by index. */
            std::vector<SushiRuntime::Error> errors; /**< The error each failed part ended with. */
    };
} // namespace OffloadTests
