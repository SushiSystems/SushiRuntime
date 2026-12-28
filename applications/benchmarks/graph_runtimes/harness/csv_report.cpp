/**************************************************************************/
/* csv_report.cpp                                                         */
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
 * @file csv_report.cpp
 * @brief Implements the appending of the comparison's rows to their result file.
 * @author Mustafa Garip
 */

#include "csv_report.hpp"

#include <cstdio>
#include <fstream>
#include <utility>

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Returns @p text with every comma and quote replaced, so it fits one field. */
        std::string field(std::string text)
        {
            for (char& c : text)
                if (c == ',' || c == '"' || c == '\n' || c == '\r')
                    c = ' ';
            return text;
        }

        /** @brief Formats @p value with four decimals, the precision every time column has. */
        std::string number(double value)
        {
            char buffer[64] = {};
            std::snprintf(buffer, sizeof(buffer), "%.4f", value);
            return buffer;
        }

        /** @brief Returns whether @p path names an existing file. */
        bool exists(const std::string& path)
        {
            return std::ifstream(path).good();
        }
    } // namespace

    std::string compiled_build_type()
    {
#ifdef GRAPH_RUNTIMES_BUILD_TYPE
        return GRAPH_RUNTIMES_BUILD_TYPE;
#else
        return "unknown";
#endif
    }

    CsvReport::CsvReport(std::string path, ProgramFacts program, MachineFacts (*read_machine)())
        : path_(std::move(path)), program_(std::move(program)), read_machine_(read_machine)
    {

    }

    bool CsvReport::append(const CaseLabel& label, const RowResult& result) const
    {
        const bool fresh = !exists(path_);
        std::ofstream out(path_, std::ios::app);
        if (!out)
            return false;
        if (fresh)
        {
            const MachineFacts machine = read_machine_();
            out << "# format_version: " << K_RESULT_FORMAT_VERSION << "\n"
                << "# operating_system: " << field(machine.operating_system) << "\n"
                << "# processor: " << field(machine.processor) << "\n"
                << "# logical_processors: " << field(machine.logical_processors) << "\n"
                << "# gpu_scheduling: " << field(machine.gpu_scheduling) << "\n"
                << "# driver_model: " << field(machine.driver_model) << "\n"
                << "# power_scheme: " << field(machine.power_scheme) << "\n"
                << "runtime,runtime_version,build_type,sycl_runtime,device,path,ran_path,variant,"
                   "shape,memory,workload,size,steps,layout,launch_nodes,recorded_layout,lanes,"
                   "edges,idle_kernels,launch_steps,predicted_step_us,measured_step_us,unit,median,"
                   "lower_quartile,upper_quartile,p95,minimum,maximum,samples,"
                   "sleep_100us_median_us,verified,note\n";
        }
        const SampleStatistics& s = result.statistics;
        const RecordingFacts& r = result.recording;
        out << field(label.runtime) << ',' << field(result.runtime_version) << ','
            << field(program_.build_type) << ',' << field(program_.sycl_runtime) << ','
            << field(result.device) << ',' << field(label.path) << ','
            << field(result.ran_path) << ',' << field(label.variant) << ','
            << call_shape_name(label.shape) << ',' << memory_kind_name(label.memory) << ','
            << workload_name(label.workload.workload) << ',' << label.workload.size << ','
            << label.workload.steps << ','
            << (label.replay ? layout_name(label.replay->layout) : "none") << ','
            << (label.replay ? label.replay->launch_nodes : 0) << ',' << field(r.layout) << ','
            << r.lanes << ',' << r.edges << ',' << r.idle_kernels << ',' << r.launch_steps << ','
            << number(r.predicted_step_us) << ',' << number(r.measured_step_us) << ','
            << time_unit(label.workload.workload) << ','
            << number(s.median) << ',' << number(s.lower_quartile) << ','
            << number(s.upper_quartile) << ',' << number(s.p95) << ',' << number(s.minimum)
            << ',' << number(s.maximum) << ',' << s.count << ','
            << number(result.sleep_100us) << ',' << (result.verified ? "yes" : "no") << ','
            << field(result.note) << "\n";
        return static_cast<bool>(out);
    }
} // namespace GraphRuntimes
