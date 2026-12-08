/**************************************************************************/
/* split_node_run.hpp                                                     */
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
 * @file split_node_run.hpp
 * @brief Declares the run of a node the partitioner cut into parts.
 * @author Mustafa Garip
 * @see modules/engine/scheduler/README.md
 */

#pragma once

#include <cstddef>

#include <sycl/sycl.hpp>

#include <SushiRuntime/core/result.hpp>

namespace SushiRuntime
{
    class PartKernels;
    namespace Internal::Graph { struct Node; class PartRunner; }
    namespace Internal::Device { class DeviceQueueSet; }

    namespace Internal::Scheduler
    {
        /**
         * @brief Opens the node's SplitProgress and starts what its placed split names, waiting on nothing.
         * @param kernels The installed part kernels, or null when none is installed.
         * @param remote Runs the parts placed on workers' devices; null when none is installed.
         * @param profiling Whether to keep each part's event and submit time in node.submitted_parts.
         * @return The event of the node's local share, which the worker polls; InvalidArgument for a node with
         *         parts and no declared split or no part kernels; or the error of a submit.
         */
        [[nodiscard]] Result<sycl::event> run_split_node(Internal::Graph::Node& node, Internal::Device::DeviceQueueSet& devices,
                                                         const PartKernels* kernels, Internal::Graph::PartRunner* remote,
                                                         bool profiling);

        /**
         * @brief Runs part @p part of node's placed split on the device its parts join on, after the node's
         *        dependencies, waiting on nothing.
         * @return The part's event, whose reap ends the share the part held; InvalidArgument when the node has
         *         no such part, no join device or no part kernels; or the error of the submit.
         */
        [[nodiscard]] Result<sycl::event> rerun_split_part(Internal::Graph::Node& node,
                                                           Internal::Device::DeviceQueueSet& devices,
                                                           const PartKernels* kernels, std::size_t part);
    } // namespace Internal::Scheduler
} // namespace SushiRuntime
