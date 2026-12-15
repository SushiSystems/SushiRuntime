/**************************************************************************/
/* sycl_graph.hpp                                                         */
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
 * @file sycl_graph.hpp
 * @brief Declares the command graph types layer 2 records with, when SYCL has the graph extension.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#pragma once

#include <sycl/sycl.hpp>
#if __has_include(<sycl/ext/oneapi/experimental/graph.hpp>)
#include <sycl/ext/oneapi/experimental/graph.hpp>
/** @brief Says whether SYCL provides the oneAPI graph extension layer 2 records with. */
#define SR_HAS_SYCL_GRAPH 1
#else
/** @brief Says whether SYCL provides the oneAPI graph extension layer 2 records with. */
#define SR_HAS_SYCL_GRAPH 0
#endif

#if SR_HAS_SYCL_GRAPH
namespace SushiRuntime
{
    namespace Internal::Execution
    {
        /** @brief Names the oneAPI graph extension. */
        namespace GraphExtension = sycl::ext::oneapi::experimental;

        /** @brief A command graph nodes are added to. */
        using ModifiableGraph = GraphExtension::command_graph<GraphExtension::graph_state::modifiable>;

        /** @brief A finalized command graph a queue replays. */
        using ExecutableGraph = GraphExtension::command_graph<GraphExtension::graph_state::executable>;

        /** @brief One node of a command graph. */
        using GraphNode = GraphExtension::node;
    } // namespace Execution
} // namespace SushiRuntime
#endif
