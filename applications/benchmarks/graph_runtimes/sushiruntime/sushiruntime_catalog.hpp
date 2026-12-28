/**************************************************************************/
/* sushiruntime_catalog.hpp                                               */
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
 * @file sushiruntime_catalog.hpp
 * @brief Declares SushiRuntimeCatalog, the rows SushiRuntime's side of the comparison measures.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <string>
#include <vector>

#include "benchmark_driver.hpp"

namespace GraphRuntimes
{
    /**
     * @brief Lists every workload shape on each of the three layers, in both call shapes, the
     *        rebuild workload in its reuse and rebuild variants, and on the replay its record
     *        variant; a replay row comes once per layout the options select.
     */
    class SushiRuntimeCatalog final : public CaseCatalog
    {
        public:
            std::vector<RunnerCase> cases(const RunOptions& options) override;

            /** @brief Names the first GPU the runtime finds, and its driver. */
            std::string device() override;

            std::string runtime_version() const override;

            /** @brief Names the SYCL implementation the library was built with, or "unknown". */
            std::string sycl_runtime() const override;
    };
} // namespace GraphRuntimes
