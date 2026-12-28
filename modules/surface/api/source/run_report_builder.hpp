/**************************************************************************/
/* run_report_builder.hpp                                                 */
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
 * @file run_report_builder.hpp
 * @brief Defines fill_run_report() and add_layer_steps(), which fill a RunReport from counts.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/report/run_report.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/execution/execution_engine.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief Adds @p steps steps that @p layer ran to @p counted. */
        inline void add_layer_steps(LayerSteps& counted, ExecutionLayer layer,
                                    std::size_t steps) noexcept
        {
            switch (layer)
            {
                case ExecutionLayer::Scheduler:
                    counted.scheduler += steps;
                    break;
                case ExecutionLayer::Chain:
                    counted.chain += steps;
                    break;
                case ExecutionLayer::Replay:
                    counted.replay += steps;
                    break;
                case ExecutionLayer::Host:
                    counted.host += steps;
                    break;
            }
        }

        /**
         * @brief Assembles a RunReport from a finished run's task and steal counts.
         * @param report The report to overwrite; reset before it is filled.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        inline void fill_run_report(
            RunReport&                   report,
            Internal::Execution::RuntimeContext&         context,
            const Internal::Execution::ExecutionMetrics& before,
            const Internal::Execution::ExecutionMetrics& after,
            std::size_t                        total_tasks)
        {
            report.reset();
            report.is_successful = true;
            report.total_tasks_executed = total_tasks;

            // The device class comes from the runtime's own inventory, which does not allocate.
            NUMANodeStatistics node;
            const Internal::Device::DeviceQueueSet& devices = context.devices();
            if (devices.count() > 0 && devices.is_gpu(0))
                node.gpu_tasks_executed = total_tasks;
            else
                node.cpu_tasks_executed = total_tasks;

            // Steal counts are the scheduler's after-minus-before counters over the whole run.
            const std::size_t stolen_intra = after.local_steals  - before.local_steals;
            const std::size_t stolen_inter = after.remote_steals - before.remote_steals;
            const std::size_t completed    = after.tasks_completed - before.tasks_completed;
            node.tasks_stolen_intra_numa = stolen_intra;
            node.tasks_stolen_inter_numa = stolen_inter;
            const std::size_t stolen_total = stolen_intra + stolen_inter;
            node.tasks_popped_local = (completed > stolen_total) ? (completed - stolen_total) : 0;
            report.numa_statistics.push_back(node);

            report.distributed_statistics.tasks_offloaded_to_network =
                after.tasks_offloaded - before.tasks_offloaded;

            report.funnelled = after.tasks_funnelled != before.tasks_funnelled;
        }

    } // namespace Detail
} // namespace SushiRuntime
