/**************************************************************************/
/* taskflow_graph_backend.cuh                                             */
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
 * @file taskflow_graph_backend.cuh
 * @brief Declares TaskflowGraphBackend, which builds a step as a tf::cudaGraph.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <optional>
#include <string>

#include <taskflow/cuda/cudaflow.hpp>

#include "run_functor.cuh"

namespace GraphRuntimes
{
    /**
     * @brief Builds a step with tf::cudaGraph::kernel and cudaTask::precede, instantiates it as
     *        a tf::cudaGraphExec once and runs it on a tf::cudaStream per step.
     */
    class TaskflowGraphBackend
    {
        public:
            /** @brief Names the path in the CSV. */
            static constexpr const char* K_PATH = "graph";

            /** @brief Names a kernel task of the graph. */
            using Node = tf::cudaTask;

            /** @brief Builds @p program's step into a new graph and instantiates it. */
            template <class Program>
            [[nodiscard]] bool prepare(const Program& program)
            {
                executable_.reset();
                graph_.emplace();
                program.build(*this);
                executable_.emplace(static_cast<cudaGraph_t>(*graph_));
                return true;
            }

            /** @brief Runs the executable once. */
            template <class Program>
            [[nodiscard]] bool run_step(const Program&)
            {
                stream_.run(*executable_);
                return true;
            }

            /** @brief Waits for the stream. */
            [[nodiscard]] bool wait()
            {
                stream_.synchronize();
                return true;
            }

            /** @brief Adds a kernel task of @p count items after the @p after_count tasks. */
            template <class Body>
            Node add(std::size_t count, const Body& body, const Node* after,
                     std::size_t after_count)
            {
                Node task = graph_->kernel(grid_for(count), block_for(count), 0,
                                           run_functor<Body>, body, count);
                for (std::size_t i = 0; i < after_count; ++i)
                {
                    Node before = after[i];
                    before.precede(task);
                }
                return task;
            }

            /** @brief Returns an empty string: Taskflow reports a failure by throwing. */
            [[nodiscard]] const std::string& failure() const noexcept
            {
                return failure_;
            }

        private:
            tf::cudaStream stream_;                       /**< The stream runs go to. */
            std::optional<tf::cudaGraph> graph_;          /**< The last graph built. */
            std::optional<tf::cudaGraphExec> executable_; /**< Its executable. */
            std::string failure_;                         /**< Always empty. */
    };
} // namespace GraphRuntimes
