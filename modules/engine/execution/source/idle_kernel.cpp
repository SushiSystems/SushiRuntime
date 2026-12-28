/**************************************************************************/
/* idle_kernel.cpp                                                        */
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
 * @file idle_kernel.cpp
 * @brief Implements record_idle_kernel(), the kernel recorded at an end of a graph with many ends.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md
 */

#include "idle_kernel.hpp"

#include <vector>

#include <sycl/sycl.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        namespace
        {
            /** @brief Names the kernel that does nothing. */
            class ReplayIdleKernel;
        } // namespace

        sycl::event record_idle_kernel(sycl::queue& recording,
                                       const std::vector<sycl::event>& after)
        {
            return recording.submit(
                [&after](sycl::handler& group)
                {
                    group.depends_on(after);
                    group.single_task<ReplayIdleKernel>(
                        []()
                        {
                        });
                });
        }

    } // namespace Internal::Execution
} // namespace SushiRuntime
