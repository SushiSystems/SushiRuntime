/**************************************************************************/
/* machine_facts.hpp                                                      */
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
 * @file machine_facts.hpp
 * @brief Declares the facts of the host machine that move launch-bound numbers.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/harness/machine_facts_windows.cpp
 */

#pragma once

#include <string>

namespace GraphRuntimes
{
    /** @brief Holds what the header of a result file says about the machine. */
    struct MachineFacts
    {
        std::string operating_system;   /**< The operating system and its build. */
        std::string processor;          /**< The CPU's name. */
        std::string logical_processors; /**< The count of hardware threads. */
        std::string gpu_scheduling;     /**< Windows hardware-accelerated GPU scheduling, or n/a. */
        std::string driver_model;       /**< Each NVIDIA GPU's driver model, n/a or unknown. */
        std::string power_scheme;       /**< The active power plan, or n/a. */
    };

    /**
     * @brief Reads the machine's facts; a fact the platform does not expose reads "unknown".
     *
     * Each platform has its own adapter file; the build compiles one.
     */
    [[nodiscard]] MachineFacts read_machine_facts();
} // namespace GraphRuntimes
