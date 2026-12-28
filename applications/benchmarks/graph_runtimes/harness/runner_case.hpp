/**************************************************************************/
/* runner_case.hpp                                                        */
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
 * @file runner_case.hpp
 * @brief Declares RunnerCase, one row a program can measure, and the label it writes.
 * @author Mustafa Garip
 */

#pragma once

#include <functional>
#include <memory>
#include <optional>
#include <string>

#include "call_shape.hpp"
#include "memory_kind.hpp"
#include "replay_choice.hpp"
#include "workload.hpp"
#include "workload_runner.hpp"

namespace GraphRuntimes
{
    /** @brief Names one row: who ran what, along which path, in which call shape. */
    struct CaseLabel
    {
        std::string runtime;            /**< sushiruntime, raw_cuda, taskflow or kokkos. */
        std::string path;               /**< The path asked for, such as replay or graph. */
        std::string variant;            /**< reuse or rebuild for the rebuild workload. */
        CallShape shape = CallShape::Steps;    /**< How a sample submits and waits. */
        MemoryKind memory = MemoryKind::Device; /**< Where the arrays live. */
        WorkloadShape workload;         /**< The workload, its size and its steps. */
        std::optional<ReplayChoice> replay; /**< What a replay row asks of its recording. */
    };

    /** @brief Pairs a row's label with the factory of the runner that measures it. */
    struct RunnerCase
    {
        CaseLabel label; /**< What the row is. */
        std::function<std::unique_ptr<WorkloadRunner>()> make; /**< Builds the runner. */
    };
} // namespace GraphRuntimes
