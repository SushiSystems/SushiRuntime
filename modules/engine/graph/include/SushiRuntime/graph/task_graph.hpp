/**************************************************************************/
/* task_graph.hpp                                                         */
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
 * @file task_graph.hpp
 * @brief Declares TaskGraph, the builder that records nodes and compiles them.
 * @author Mustafa Garip
 * @see modules/engine/graph/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <optional>
#include <vector>
#include <sycl/sycl.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/profile/profile.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/late_bindings.hpp>
#include <SushiRuntime/task/task_types.hpp>
#include <SushiRuntime/task/task_work.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/graph/compiled_graph.hpp>

namespace SushiRuntime 
{
    namespace Internal::Graph
    {
        struct Node;

        /**
         * @brief Records task nodes, orders them by the regions they touch and compiles them
         *        into a CompiledGraph; it runs nothing.
         * @see modules/engine/graph/README.md
         */
        class SUSHIRUNTIME_API TaskGraph 
        {
            public:
                /** @brief Stands for "no node carries an index yet". */
                static constexpr std::uint32_t K_NO_REGISTRATION = static_cast<std::uint32_t>(-1);

                /**
                 * @brief Adds nodes and edges to the nodes of a graph, given in insertion order,
                 *        before compile() finds the roots and leaves.
                 */
                using NodeSplice = std::function<Result<void>(std::vector<sushi_ptr<Node>>&)>;

                /** @brief Creates an empty task graph. */
                TaskGraph();

                /** @brief Destroys the graph and cleans up task states. */
                ~TaskGraph();

                /** @brief Disable copy for Pimpl safety and state integrity. */
                TaskGraph(const TaskGraph&) = delete;
                TaskGraph& operator=(const TaskGraph&) = delete;

                /**
                 * @brief Adds a device task whose work receives a sycl::handler.
                 * @param registration Index to stamp on this node; none draws a fresh one.
                 * @pre registration, when given, is an index reserve_registration() returned here.
                 * @return The node added; the graph owns it, then the plan compile() returns.
                 * @see modules/engine/graph/README.md
                 */
                Node& add_node(TaskWork work, const std::vector<sycl::event>& dependencies = {},
                               std::optional<std::uint32_t> registration = std::nullopt);

                /**
                 * @brief Adds a device task ordered by the USM regions it touches.
                 * @param registration Index to stamp on this node; see the first add_node().
                 * @return The node added; the graph owns it, then the plan compile() returns.
                 * @see modules/engine/graph/README.md
                 */
                Node& add_node(TaskWork work,
                               const std::vector<BufferRegion>& read_access,
                               const std::vector<BufferRegion>& write_access,
                               const std::vector<sycl::event>& dependencies = {},
                               std::optional<std::uint32_t> registration = std::nullopt);

                /**
                 * @brief Adds a device task carrying a late-binding block.
                 * @param bindings Shared per-step controls; null behaves like the plain overload.
                 * @param registration Index to stamp on this node; see the first add_node().
                 * @return The node added; the graph owns it, then the plan compile() returns.
                 * @see modules/engine/graph/README.md
                 */
                Node& add_node(TaskWork work,
                               const std::vector<BufferRegion>& read_access,
                               const std::vector<BufferRegion>& write_access,
                               std::shared_ptr<LateBindings> bindings,
                               const std::vector<sycl::event>& dependencies = {},
                               std::optional<std::uint32_t> registration = std::nullopt);

                /**
                 * @brief Names the node most recently added to this graph.
                 * @param name Persistent label, stored not copied; null, or no node yet added, does
                 *        nothing.
                 * @see modules/engine/graph/README.md
                 */
                void name_last_node(const char* name) noexcept;

                /**
                 * @brief Returns the node most recently added, for a caller reading its state.
                 * @return The node, or nullptr while the graph holds no node.
                 */
                const Node* last_node_added() const noexcept;

                /**
                 * @brief Returns the node most recently added, for a caller stamping it.
                 * @return The node, or nullptr while the graph holds no node.
                 * @pre The caller is the thread that added the node, before compile().
                 */
                Node* last_node_added() noexcept;

                /**
                 * @brief Draws a fresh registration index from this graph's counter.
                 * @return An index any number of later add calls on this graph may be given.
                 * @see modules/engine/graph/README.md
                 */
                std::uint32_t reserve_registration() noexcept;

                /**
                 * @brief Adds a semantic task with explicit device work and a host fallback.
                 * @param registration Index to stamp on this node; see the first add_node().
                 * @return The node added; the graph owns it, then the plan compile() returns.
                 * @see modules/engine/graph/README.md
                 */
                Node& add_task(const TaskMetadata& metadata,
                               const std::vector<BufferRegion>& read_access,
                               const std::vector<BufferRegion>& write_access,
                               TaskWork device_work,
                               HostWork fallback_work,
                               const std::vector<sycl::event>& dependencies = {},
                               std::optional<std::uint32_t> registration = std::nullopt);

                /**
                 * @brief Adds a semantic task with a host-side fallback only.
                 * @param registration Index to stamp on this node; see the first add_node().
                 * @return The node added; the graph owns it, then the plan compile() returns.
                 * @see modules/engine/graph/README.md
                 */
                Node& add_task(const TaskMetadata& metadata,
                               const std::vector<BufferRegion>& read_access,
                               const std::vector<BufferRegion>& write_access,
                               HostWork fallback_work,
                               const std::vector<sycl::event>& dependencies = {},
                               std::optional<std::uint32_t> registration = std::nullopt);


                /**
                 * @brief Adds a pure-CPU task run natively, with no SYCL submission.
                 * @param work Callable run once on a worker thread; submits no SYCL work.
                 * @param registration Index to stamp on this node; see the first add_node().
                 * @return The node added; the graph owns it, then the plan compile() returns.
                 * @see modules/engine/graph/README.md
                 */
                Node& add_native(const std::vector<BufferRegion>& read_access,
                                 const std::vector<BufferRegion>& write_access,
                                 std::function<void()> work,
                                 const std::vector<sycl::event>& dependencies = {},
                                 std::optional<std::uint32_t> registration = std::nullopt);

                /**
                 * @brief Resolves data dependencies and produces a CompiledGraph ready to execute.
                 * @pre Every node is inserted first; not thread-safe against add_node() or add_task().
                 * @param collector Takes the compile's zone and values.
                 * @param splice When set, changes the nodes first, in insertion order.
                 * @return The plan, the splice's error, or an InvalidGraph error naming a cycle node.
                 * @see modules/engine/graph/README.md
                 */
                [[nodiscard]] Result<CompiledGraph>
                compile(Profile::Collector& collector = Profile::process_collector(),
                        const NodeSplice& splice = NodeSplice());

                /**
                 * @brief Hands off the built nodes without finalising a plan.
                 * @return The region's nodes, in insertion order; empty if none.
                 * @see modules/engine/graph/README.md
                 */
                std::vector<sushi_ptr<SushiRuntime::Internal::Graph::Node>> take_nodes();

                /**
                 * @brief Drops what a build left and makes the graph behave as a new one.
                 * @pre No thread is recording into this graph.
                 * @see docs/design/PLAN_BUILD_COST/README.md
                 */
                void restart();

                /**
                 * @brief Returns how many record blocks the graph has allocated in its lifetime.
                 * @see modules/engine/graph/README.md
                 */
                [[nodiscard]] std::size_t record_blocks_allocated() const noexcept;

            private:
                struct Impl;
                sushi_ptr<Impl> impl_;
        };
    
    } // namespace Graph
} // namespace SushiRuntime
