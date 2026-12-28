/**************************************************************************/
/* cuda_idle_ends_backend.cuh                                             */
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
 * @file cuda_idle_ends_backend.cuh
 * @brief Declares CudaIdleEndsBackend, a CUDA graph with one idle root and one idle sink.
 * @author Mustafa Garip
 */

#pragma once

#include <string>

#include "cuda_graph_backend.cuh"
#include "idle_ends_program.cuh"

namespace GraphRuntimes
{
    /** @brief Builds a step as CudaGraphBackend does, between two kernels that do nothing. */
    class CudaIdleEndsBackend
    {
        public:
            /** @brief Names the path in the CSV. */
            static constexpr const char* K_PATH = "graph_idle_ends";

            /** @brief Builds @p program's step between idle kernels and instantiates it. */
            template <class Program>
            [[nodiscard]] bool prepare(const Program& program)
            {
                return graph_.prepare(IdleEndsProgram<Program>(program));
            }

            /** @brief Launches the executable once. */
            template <class Program>
            [[nodiscard]] bool run_step(const Program& program)
            {
                return graph_.run_step(program);
            }

            /** @brief Waits for the stream. */
            [[nodiscard]] bool wait()
            {
                return graph_.wait();
            }

            /** @brief Returns the first failure, or an empty string. */
            [[nodiscard]] const std::string& failure() const noexcept
            {
                return graph_.failure();
            }

        private:
            CudaGraphBackend graph_; /**< Builds and launches the graph. */
    };
} // namespace GraphRuntimes
