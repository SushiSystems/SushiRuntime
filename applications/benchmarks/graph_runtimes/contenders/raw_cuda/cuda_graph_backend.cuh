/**************************************************************************/
/* cuda_graph_backend.cuh                                                 */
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
 * @file cuda_graph_backend.cuh
 * @brief Declares CudaGraphBackend, which builds a step as an explicit CUDA graph.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <string>

#include <cuda_runtime.h>

#include "cuda_failure.cuh"
#include "run_functor.cuh"

namespace GraphRuntimes
{
    /**
     * @brief Builds a step's nodes and edges with cudaGraphAddKernelNode, instantiates it once
     *        and launches it per step; refresh() updates the executable in place.
     */
    class CudaGraphBackend
    {
        public:
            /** @brief Names the path in the CSV. */
            static constexpr const char* K_PATH = "graph";

            /** @brief Names a kernel node of the graph. */
            using Node = cudaGraphNode_t;

            /** @brief Creates the stream graphs launch on. */
            CudaGraphBackend()
            {
                static_cast<void>(cuda_succeeded(
                    cudaStreamCreateWithFlags(&stream_, cudaStreamNonBlocking),
                    "cudaStreamCreateWithFlags", failure_));
            }

            CudaGraphBackend(const CudaGraphBackend&) = delete;

            CudaGraphBackend(CudaGraphBackend&&) = delete;

            CudaGraphBackend& operator=(const CudaGraphBackend&) = delete;

            CudaGraphBackend& operator=(CudaGraphBackend&&) = delete;

            ~CudaGraphBackend()
            {
                release_executable();
                release_graph();
                if (stream_ != nullptr)
                    static_cast<void>(cudaStreamDestroy(stream_));
            }

            /** @brief Builds @p program's step into a new graph and instantiates it. */
            template <class Program>
            [[nodiscard]] bool prepare(const Program& program)
            {
                release_executable();
                if (!build(program))
                    return false;
                return cuda_succeeded(cudaGraphInstantiate(&executable_, graph_, 0),
                                      "cudaGraphInstantiate", failure_);
            }

            /**
             * @brief Builds @p program's step into a new graph and updates the executable with
             *        it, instantiating anew only when the update is refused.
             */
            template <class Program>
            [[nodiscard]] bool refresh(const Program& program)
            {
                if (executable_ == nullptr)
                    return prepare(program);
                if (!build(program))
                    return false;
                cudaGraphExecUpdateResultInfo result = {};
                if (cudaGraphExecUpdate(executable_, graph_, &result) == cudaSuccess)
                    return true;
                // A refused update is also the last error; clearing it keeps later checks true.
                static_cast<void>(cudaGetLastError());
                release_executable();
                return cuda_succeeded(cudaGraphInstantiate(&executable_, graph_, 0),
                                      "cudaGraphInstantiate", failure_);
            }

            /** @brief Launches the executable once. */
            template <class Program>
            [[nodiscard]] bool run_step(const Program&)
            {
                return cuda_succeeded(cudaGraphLaunch(executable_, stream_), "cudaGraphLaunch",
                                      failure_);
            }

            /** @brief Waits for the stream. */
            [[nodiscard]] bool wait()
            {
                return cuda_succeeded(cudaStreamSynchronize(stream_), "cudaStreamSynchronize",
                                      failure_);
            }

            /** @brief Adds a kernel node of @p count items after the @p after_count nodes. */
            template <class Body>
            Node add(std::size_t count, const Body& body, const Node* after,
                     std::size_t after_count)
            {
                Body argument = body;
                std::size_t items = count;
                void* arguments[] = {&argument, &items};
                cudaKernelNodeParams parameters = {};
                parameters.func = reinterpret_cast<void*>(&run_functor<Body>);
                parameters.gridDim = grid_for(count);
                parameters.blockDim = block_for(count);
                parameters.kernelParams = arguments;
                Node node = nullptr;
                static_cast<void>(cuda_succeeded(
                    cudaGraphAddKernelNode(&node, graph_, after, after_count, &parameters),
                    "cudaGraphAddKernelNode", failure_));
                return node;
            }

            /** @brief Returns the first failure, or an empty string. */
            [[nodiscard]] const std::string& failure() const noexcept
            {
                return failure_;
            }

        private:
            /** @brief Replaces the graph with an empty one and builds @p program's step. */
            template <class Program>
            bool build(const Program& program)
            {
                release_graph();
                if (!cuda_succeeded(cudaGraphCreate(&graph_, 0), "cudaGraphCreate", failure_))
                    return false;
                program.build(*this);
                return failure_.empty();
            }

            /** @brief Destroys the graph, if any. */
            void release_graph() noexcept
            {
                if (graph_ != nullptr)
                    static_cast<void>(cudaGraphDestroy(graph_));
                graph_ = nullptr;
            }

            /** @brief Destroys the executable, if any. */
            void release_executable() noexcept
            {
                if (executable_ != nullptr)
                    static_cast<void>(cudaGraphExecDestroy(executable_));
                executable_ = nullptr;
            }

            cudaStream_t stream_ = nullptr;         /**< The stream launches go to. */
            cudaGraph_t graph_ = nullptr;           /**< The last graph built. */
            cudaGraphExec_t executable_ = nullptr;  /**< Its executable. */
            std::string failure_;                   /**< The first failure, or empty. */
    };
} // namespace GraphRuntimes
