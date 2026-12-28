/**************************************************************************/
/* row_arguments.cpp                                                      */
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
 * @file row_arguments.cpp
 * @brief Implements row_arguments().
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#include "row_arguments.hpp"

#include <sstream>

namespace GraphRuntimes
{
    std::string row_arguments(const CaseLabel& label, std::size_t samples, std::size_t warmups)
    {
        std::ostringstream out;
        out << "--workload " << workload_name(label.workload.workload) << " --size "
            << label.workload.size << " --steps " << label.workload.steps << " --path "
            << label.path << " --shape " << call_shape_name(label.shape) << " --variant "
            << label.variant << " --memory " << memory_kind_name(label.memory);
        if (label.replay)
            out << " --layout " << layout_name(label.replay->layout) << " --launch-nodes "
                << label.replay->launch_nodes;
        out << " --samples " << samples << " --warmup " << warmups;
        return out.str();
    }
} // namespace GraphRuntimes
