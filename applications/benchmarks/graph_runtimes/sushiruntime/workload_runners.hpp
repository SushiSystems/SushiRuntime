/**************************************************************************/
/* workload_runners.hpp                                                   */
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
 * @file workload_runners.hpp
 * @brief Declares the factories of SushiRuntime's runners, one per workload.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <memory>

#include <SushiRuntime/machine/device_kind.hpp>

#include "call_shape.hpp"
#include "memory_kind.hpp"
#include "rebuild_variant.hpp"
#include "replay_choice.hpp"
#include "runtime_path.hpp"
#include "workload.hpp"
#include "workload_runner.hpp"

namespace GraphRuntimes
{
    /** @brief Holds what a SushiRuntime row runs and how. */
    struct RowSetup
    {
        RuntimePath path = RuntimePath::Chain;  /**< The layer asked for. */
        MemoryKind memory = MemoryKind::Device; /**< Where the arrays live. */
        CallShape shape = CallShape::Steps;     /**< How a sample submits and waits. */
        WorkloadShape workload;                 /**< The workload, its size and its steps. */
        ReplayChoice replay;                    /**< What a replay asks of its recording. */
        /** @brief The kind of device the runtime drives; it drives no other kind. */
        SushiRuntime::DeviceKind device = SushiRuntime::DeviceKind::GPU;
    };

    /** @brief Returns the runner of the chain workload, W1. */
    [[nodiscard]] std::unique_ptr<WorkloadRunner> make_chain_runner(const RowSetup& setup);

    /** @brief Returns the runner of the fan-out workload, W2. */
    [[nodiscard]] std::unique_ptr<WorkloadRunner> make_fan_out_runner(const RowSetup& setup);

    /** @brief Returns the runner of the wavefront workload, W3. */
    [[nodiscard]] std::unique_ptr<WorkloadRunner> make_wavefront_runner(const RowSetup& setup);

    /** @brief Returns the runner of the rebuild workload, W4; every iteration runs one step. */
    [[nodiscard]] std::unique_ptr<WorkloadRunner> make_rebuild_runner(const RowSetup& setup,
                                                                      RebuildVariant variant);

    /**
     * @brief Returns the runner of the rebuild workload's record variant, W4 on the replay: each
     *        iteration builds a new plan and times its first replayed step against its second.
     */
    [[nodiscard]] std::unique_ptr<WorkloadRunner> make_record_runner(const RowSetup& setup);

    /**
     * @brief Returns the runner of the rebuild workload's handed variant, W4 recorded once, whose
     *        first kernel copies the values the others add, so that no capture changes.
     */
    [[nodiscard]] std::unique_ptr<WorkloadRunner> make_handed_runner(const RowSetup& setup);

    /** @brief Returns the runner of the pipeline workload, W5. */
    [[nodiscard]] std::unique_ptr<WorkloadRunner> make_pipeline_runner(const RowSetup& setup);
} // namespace GraphRuntimes
