/**************************************************************************/
/* run_functor.cuh                                                        */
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
 * @file run_functor.cuh
 * @brief Declares the kernel raw CUDA and Taskflow launch a body with, and its geometry.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>

#include <cuda_runtime.h>

namespace GraphRuntimes
{
    /** @brief Threads per block of a launch with more than one item. */
    constexpr unsigned int K_BLOCK_THREADS = 256;

    /** @brief Calls @p body once per index below @p count, one thread per index. */
    template <class Body>
    __global__ void run_functor(Body body, std::size_t count)
    {
        const std::size_t i = static_cast<std::size_t>(blockIdx.x) * blockDim.x + threadIdx.x;
        if (i < count)
            body(i);
    }

    /** @brief Returns the blocks a launch of @p count items takes. */
    inline dim3 grid_for(std::size_t count) noexcept
    {
        return dim3(static_cast<unsigned int>((count + K_BLOCK_THREADS - 1) / K_BLOCK_THREADS));
    }

    /** @brief Returns the threads per block of a launch of @p count items. */
    inline dim3 block_for(std::size_t count) noexcept
    {
        return dim3(static_cast<unsigned int>(count < K_BLOCK_THREADS ? count : K_BLOCK_THREADS));
    }
} // namespace GraphRuntimes
