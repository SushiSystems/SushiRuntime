/**************************************************************************/
/* idle_kernel.hpp                                                        */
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
 * @file idle_kernel.hpp
 * @brief Declares record_idle_kernel(), the kernel recorded at an end of a graph with many ends.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
 */

#pragma once

#include <vector>

#include <sycl/sycl.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /**
         * @brief Records one kernel of one work-item that does nothing after @p after, and returns
         *        its event.
         * @param recording A queue that records into a command graph.
         * @throws What the recording throws.
         * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
         */
        [[nodiscard]] sycl::event record_idle_kernel(sycl::queue& recording,
                                                     const std::vector<sycl::event>& after);

    } // namespace Internal::Execution
} // namespace SushiRuntime
