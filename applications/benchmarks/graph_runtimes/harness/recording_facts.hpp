/**************************************************************************/
/* recording_facts.hpp                                                    */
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
 * @file recording_facts.hpp
 * @brief Declares RecordingFacts, what a runtime says of the graph it replayed for a row.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <string>

namespace GraphRuntimes
{
    /**
     * @brief Holds what the recording behind a row's last sample was; a row that replayed none
     *        keeps the defaults.
     */
    struct RecordingFacts
    {
            /** @brief How the recording lays the plan out, as the runtime names it. */
            std::string layout = "none";
            std::size_t lanes = 0; /**< Lanes of the layout. */
            std::size_t edges = 0; /**< Edges between the plan's nodes in one recorded step. */
            std::size_t idle_kernels = 0;   /**< Idle kernels at the ends of the graph. */
            std::size_t launch_steps = 0;   /**< Steps one launch runs. */
            double predicted_step_us = 0.0; /**< Step time a cost model predicted, or zero. */
            double measured_step_us = 0.0;  /**< Step time a race measured, or zero. */
    };
} // namespace GraphRuntimes
