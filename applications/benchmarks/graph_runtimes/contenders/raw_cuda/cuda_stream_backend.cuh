/**************************************************************************/
/* cuda_stream_backend.cuh                                                */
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
 * @file cuda_stream_backend.cuh
 * @brief Declares CudaStreamBackend, which launches every node of a step on one stream.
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
    /** @brief Launches a step's nodes in build order on one non-blocking stream. */
    class CudaStreamBackend
    {
        public:
            /** @brief Names the path in the CSV. */
            static constexpr const char* K_PATH = "stream";

            /** @brief Stands for a launched node; a stream orders nodes by launch. */
            struct Node
            {

            };

            /** @brief Creates the stream. */
            CudaStreamBackend()
            {
                static_cast<void>(cuda_succeeded(
                    cudaStreamCreateWithFlags(&stream_, cudaStreamNonBlocking),
                    "cudaStreamCreateWithFlags", failure_));
            }

            CudaStreamBackend(const CudaStreamBackend&) = delete;

            CudaStreamBackend(CudaStreamBackend&&) = delete;

            CudaStreamBackend& operator=(const CudaStreamBackend&) = delete;

            CudaStreamBackend& operator=(CudaStreamBackend&&) = delete;

            ~CudaStreamBackend()
            {
                if (stream_ != nullptr)
                    static_cast<void>(cudaStreamDestroy(stream_));
            }

            /** @brief Does nothing: a stream builds nothing ahead of a step. */
            template <class Program>
            [[nodiscard]] bool prepare(const Program&)
            {
                return failure_.empty();
            }

            /** @brief Launches every node of one step of @p program. */
            template <class Program>
            [[nodiscard]] bool run_step(const Program& program)
            {
                program.build(*this);
                return cuda_succeeded(cudaGetLastError(), "kernel launch", failure_);
            }

            /** @brief Waits for the stream. */
            [[nodiscard]] bool wait()
            {
                return cuda_succeeded(cudaStreamSynchronize(stream_), "cudaStreamSynchronize",
                                      failure_);
            }

            /** @brief Launches @p body over @p count items; the stream already orders it. */
            template <class Body>
            Node add(std::size_t count, const Body& body, const Node*, std::size_t)
            {
                run_functor<<<grid_for(count), block_for(count), 0, stream_>>>(body, count);
                return {};
            }

            /** @brief Returns the first failure, or an empty string. */
            [[nodiscard]] const std::string& failure() const noexcept
            {
                return failure_;
            }

        private:
            cudaStream_t stream_ = nullptr; /**< The stream every node runs on. */
            std::string failure_;           /**< The first failure, or empty. */
    };
} // namespace GraphRuntimes
