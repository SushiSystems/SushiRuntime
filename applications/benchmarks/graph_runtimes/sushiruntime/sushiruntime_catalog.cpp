/**************************************************************************/
/* sushiruntime_catalog.cpp                                               */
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
 * @file sushiruntime_catalog.cpp
 * @brief Implements the list of rows SushiRuntime's side of the comparison measures.
 * @author Mustafa Garip
 */

#include "sushiruntime_catalog.hpp"

#include <functional>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/api/runtime/advanced_controls.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/runtime/sycl_toolchain.hpp>
#include <SushiRuntime/core/version.hpp>
#include <SushiRuntime/machine/device_description.hpp>

#include "replay_choice.hpp"
#include "row_plan.hpp"
#include "workload_runners.hpp"
#include "workload_table.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Makes the runner of one row; only a rebuilding workload reads the variant. */
        using RunnerMaker = std::unique_ptr<WorkloadRunner> (*)(const RowSetup&, RebuildVariant);

        /** @brief Pairs a workload with the maker of its rows' runners. */
        struct WorkloadRunnerMaker
        {
            Workload workload; /**< The workload. */
            RunnerMaker make;  /**< Makes the runner of one of its rows. */
        };

        /** @brief Returns the runner of a row of a stepped workload, which has no variant. */
        template <std::unique_ptr<WorkloadRunner> (*Make)(const RowSetup&)>
        std::unique_ptr<WorkloadRunner> stepped(const RowSetup& setup, RebuildVariant)
        {
            return Make(setup);
        }

        /** @brief Returns the runner of a rebuild row: its variant's own, or a rebuild runner. */
        std::unique_ptr<WorkloadRunner> rebuilt(const RowSetup& setup, RebuildVariant variant)
        {
            if (variant == RebuildVariant::Record)
                return make_record_runner(setup);
            if (variant == RebuildVariant::Handed)
                return make_handed_runner(setup);
            return make_rebuild_runner(setup, variant);
        }

        /** @brief Lists the maker of every workload's runners; a new workload is one more row. */
        constexpr WorkloadRunnerMaker K_RUNNER_MAKERS[] = {
            {Workload::Chain, &stepped<&make_chain_runner>},
            {Workload::FanOut, &stepped<&make_fan_out_runner>},
            {Workload::Wavefront, &stepped<&make_wavefront_runner>},
            {Workload::Rebuild, &rebuilt},
            {Workload::Pipeline, &stepped<&make_pipeline_runner>},
        };

        /** @brief Returns the factory of the runner of @p setup's row. */
        std::function<std::unique_ptr<WorkloadRunner>()> factory_of(
            const RowSetup& setup, const std::optional<RebuildVariant>& variant)
        {
            const RunnerMaker make = row_of(K_RUNNER_MAKERS, setup.workload.workload).make;
            return [setup, make, kept = variant.value_or(RebuildVariant::Rebuild)]
            {
                return make(setup, kept);
            };
        }

        /** @brief Returns the label of a SushiRuntime row. */
        CaseLabel label_of(const RowSetup& setup, const std::optional<RebuildVariant>& variant)
        {
            CaseLabel label;
            label.runtime = "sushiruntime";
            label.path = runtime_path_name(setup.path);
            label.variant = variant_column(variant);
            label.shape = setup.shape;
            label.memory = setup.memory;
            label.workload = setup.workload;
            if (setup.path == RuntimePath::Replay)
                label.replay = setup.replay;
            return label;
        }

        /**
         * @brief Returns the layouts the rows of @p path run @p workload with: those the options
         *        select on the replay, and one row on a path that records nothing.
         */
        std::vector<ReplayLayout> layouts_of(RuntimePath path, Workload workload,
                                             const RunOptions& options)
        {
            if (path != RuntimePath::Replay)
                return {ReplayLayout{}};
            return layouts_to_run(options.layout, workload);
        }

        /**
         * @brief Returns the layers SushiRuntime's rows run on, each with the reuse, update and
         *        rebuild variants, and the replay, which alone records, with the record and
         *        handed variants too.
         */
        std::vector<PathRows> runtime_paths()
        {
            std::vector<PathRows> paths;
            for (const RuntimePath path : K_RUNTIME_PATHS)
            {
                std::vector<RebuildVariant> rebuilds{
                    RebuildVariant::Reuse, RebuildVariant::Update, RebuildVariant::Rebuild};
                if (path == RuntimePath::Replay)
                {
                    rebuilds.push_back(RebuildVariant::Record);
                    rebuilds.push_back(RebuildVariant::Handed);
                }
                paths.push_back({runtime_path_name(path), std::move(rebuilds)});
            }
            return paths;
        }
    } // namespace

    std::vector<RunnerCase> SushiRuntimeCatalog::cases(const RunOptions& options)
    {
        std::vector<RunnerCase> rows;
        for (const RowPlan& row : plan_rows(options, runtime_paths()))
        {
            RowSetup setup;
            setup.path = K_RUNTIME_PATHS[row.path];
            setup.memory = options.memory;
            setup.shape = row.shape;
            setup.workload = row.workload;
            for (const ReplayLayout& layout :
                 layouts_of(setup.path, row.workload.workload, options))
            {
                setup.replay = ReplayChoice{layout, options.launch_nodes};
                rows.push_back({label_of(setup, row.variant), factory_of(setup, row.variant)});
            }
        }
        return rows;
    }

    std::string SushiRuntimeCatalog::device()
    {
        SushiRuntime::Result<SushiRuntime::Runtime> runtime = SushiRuntime::Runtime::create();
        if (!runtime)
            return "no runtime: " + runtime.error().message;
        const std::vector<SushiRuntime::DeviceDescription> devices =
            runtime.value().advanced().devices();
        for (const SushiRuntime::DeviceDescription& description : devices)
            if (description.kind == SushiRuntime::DeviceKind::GPU)
                return description.name + " driver " + description.driver_version;
        return devices.empty() ? "no device" : devices.front().name;
    }

    std::string SushiRuntimeCatalog::runtime_version() const
    {
        return SUSHIRUNTIME_VERSION_STRING;
    }

    std::string SushiRuntimeCatalog::sycl_runtime() const
    {
        return SushiRuntime::sycl_toolchain();
    }
} // namespace GraphRuntimes
