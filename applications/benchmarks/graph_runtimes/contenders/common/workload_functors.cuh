/**************************************************************************/
/* workload_functors.cuh                                                  */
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
 * @file workload_functors.cuh
 * @brief Declares the per-index bodies the contenders' workloads are built from.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <cuda_runtime.h>

namespace GraphRuntimes
{
    /** @brief Sets out[0] to in[0] plus increment: a chain node. */
    struct AddIncrement
    {
        const std::int32_t* in; /**< The element read. */
        std::int32_t* out;      /**< The element written. */
        std::int32_t increment; /**< The value added. */

        /** @brief Runs the body; the index is unused, the launch has one item. */
        __host__ __device__ void operator()(std::size_t) const
        {
            out[0] = in[0] + increment;
        }
    };

    /** @brief Sets out[i] to in[i]: the first kernel of a handed chain. */
    struct CopyValue
    {
        const std::int32_t* in; /**< The values the host wrote. */
        std::int32_t* out;      /**< Their copy in device memory. */

        /** @brief Copies element @p i. */
        __host__ __device__ void operator()(std::size_t i) const
        {
            out[i] = in[i];
        }
    };

    /** @brief Sets out[0] to in[0] plus what it finds at increment: a handed chain node. */
    struct AddHandedValue
    {
        const std::int32_t* in;        /**< The element read. */
        std::int32_t* out;             /**< The element written. */
        const std::int32_t* increment; /**< Where the value added lies. */

        /** @brief Runs the body; the index is unused, the launch has one item. */
        __host__ __device__ void operator()(std::size_t) const
        {
            out[0] = in[0] + *increment;
        }
    };

    /** @brief Sets out[0] to in[0] plus one: a fan-out branch. */
    struct AddOne
    {
        const std::int32_t* in; /**< The element read. */
        std::int32_t* out;      /**< The element written. */

        /** @brief Runs the body; the index is unused, the launch has one item. */
        __host__ __device__ void operator()(std::size_t) const
        {
            out[0] = in[0] + 1;
        }
    };

    /** @brief Sums count values into sum[0]: the fan-out's join. */
    struct SumAll
    {
        const std::int32_t* values; /**< The branch outputs. */
        std::int64_t* sum;          /**< The element written. */
        std::size_t count;          /**< How many values to sum. */

        /** @brief Runs the body; the index is unused, the launch has one item. */
        __host__ __device__ void operator()(std::size_t) const
        {
            std::int64_t total = 0;
            for (std::size_t k = 0; k < count; ++k)
                total += values[k];
            sum[0] = total;
        }
    };

    /** @brief Sets one float of a wavefront cell to its larger neighbour plus one. */
    struct WavefrontCell
    {
        const float* top;  /**< The cell above, or null on the first row. */
        const float* left; /**< The cell to the left, or null on the first column. */
        float* out;        /**< The cell written. */

        /** @brief Updates float @p i of the cell. */
        __host__ __device__ void operator()(std::size_t i) const
        {
            const float above = top != nullptr ? top[i] : 0.0f;
            const float before = left != nullptr ? left[i] : 0.0f;
            out[i] = (above > before ? above : before) + 1.0f;
        }
    };

    /** @brief Sets out[i] to alpha * x[i] + in[i]: one pipeline stage. */
    struct AxpyStage
    {
        float alpha;     /**< The scale. */
        const float* x;  /**< The x array. */
        const float* in; /**< The previous stage's output. */
        float* out;      /**< This stage's output. */

        /** @brief Updates element @p i. */
        __host__ __device__ void operator()(std::size_t i) const
        {
            out[i] = alpha * x[i] + in[i];
        }
    };
} // namespace GraphRuntimes
