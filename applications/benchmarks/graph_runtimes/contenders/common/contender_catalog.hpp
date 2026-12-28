/**************************************************************************/
/* contender_catalog.hpp                                                  */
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
 * @file contender_catalog.hpp
 * @brief Declares ContenderCatalog, the rows one contender runtime measures.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <functional>
#include <memory>
#include <string>
#include <utility>
#include <vector>

#include "benchmark_driver.hpp"
#include "call_shape.hpp"
#include "memory_kind.hpp"
#include "rebuild_variant.hpp"
#include "workload.hpp"
#include "workload_runner.hpp"

namespace GraphRuntimes
{
    /** @brief Holds what a contender row runs and how. */
    struct ContenderRow
    {
        MemoryKind memory = MemoryKind::Device; /**< Where the arrays live. */
        CallShape shape = CallShape::Steps;     /**< How a sample submits and waits. */
        WorkloadShape workload;                 /**< The workload, its size and its steps. */
    };

    /** @brief Builds the runner of one contender row. */
    using ContenderFactory = std::function<std::unique_ptr<WorkloadRunner>(const ContenderRow&)>;

    /** @brief Names one path a contender offers and the factories of its rows. */
    struct ContenderPath
    {
        std::string name;          /**< Such as stream or graph. */
        ContenderFactory stepped;  /**< Rows of every workload but rebuild, in both shapes. */
        std::vector<std::pair<RebuildVariant, ContenderFactory>> rebuilds; /**< Rebuild rows. */
    };

    /** @brief Returns the name of the device a contender's rows run on and its driver. */
    using DeviceName = std::function<std::string()>;

    /** @brief Lists every workload shape on each path a contender offers. */
    class ContenderCatalog final : public CaseCatalog
    {
        public:
            /** @brief Binds the contender's name, version, paths and the reader of its device. */
            ContenderCatalog(std::string runtime, std::string version,
                             std::vector<ContenderPath> paths, DeviceName device_name);

            std::vector<RunnerCase> cases(const RunOptions& options) override;

            /** @brief Returns what the device reader gives. */
            std::string device() override;

            std::string runtime_version() const override;

            /** @brief Returns "none": a contender runs on CUDA, not on SYCL. */
            std::string sycl_runtime() const override;

        private:
            std::string runtime_;              /**< The contender's name in the CSV. */
            std::string version_;              /**< Its version. */
            std::vector<ContenderPath> paths_; /**< The paths it offers. */
            DeviceName device_name_;           /**< Names the device the rows run on. */
    };
} // namespace GraphRuntimes
