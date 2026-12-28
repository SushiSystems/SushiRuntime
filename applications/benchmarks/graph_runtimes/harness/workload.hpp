/**************************************************************************/
/* workload.hpp                                                           */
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
 * @file workload.hpp
 * @brief Declares the five workloads of the graph runtime comparison and their default sizes.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

namespace GraphRuntimes
{
    /** @brief Names the five workloads of docs/reference/BENCHMARKS.md, W1 to W5. */
    enum class Workload : std::uint8_t
    {
        Chain,     /**< W1: N dependent single-item kernels. */
        FanOut,    /**< W2: W independent single-item kernels into one join. */
        Wavefront, /**< W3: a G by G grid of cells, each after its top and left neighbours. */
        Rebuild,   /**< W4: a chain of N kernels recorded, built and run every iteration. */
        Pipeline   /**< W5: sixteen dependent AXPY stages over one large array. */
    };

    /** @brief Holds one size of one workload and the steps one sample runs. */
    struct WorkloadShape
    {
        Workload workload = Workload::Chain; /**< The workload. */
        std::size_t size = 0;                /**< N, W, G or the element count, per workload. */
        std::size_t steps = 0;               /**< Steps, or rebuild iterations, per sample. */
    };

    /** @brief Number of AXPY stages of the pipeline workload. */
    constexpr std::size_t K_PIPELINE_STAGES = 16;

    /** @brief Number of floats each cell of the wavefront workload updates. */
    constexpr std::size_t K_WAVEFRONT_CELL_FLOATS = 4096;

    /** @brief Returns the name a workload has on the command line and in the CSV. */
    [[nodiscard]] const char* workload_name(Workload workload) noexcept;

    /** @brief Returns the workload a command-line name names, or nothing for an unknown name. */
    [[nodiscard]] std::optional<Workload> parse_workload(const std::string& name);

    /** @brief Returns the five workloads in table order. */
    [[nodiscard]] std::vector<Workload> every_workload();

    /** @brief Returns the shapes the table runs for @p workload when no size is given. */
    [[nodiscard]] std::vector<WorkloadShape> default_shapes(Workload workload);

    /**
     * @brief Returns whether a row of @p workload records and builds its graph every iteration,
     *        so it runs one call shape and a row per rebuild variant.
     */
    [[nodiscard]] bool rebuilds_every_iteration(Workload workload) noexcept;

    /** @brief Returns whether two nodes of @p workload may run at once, so its layout matters. */
    [[nodiscard]] bool runs_nodes_side_by_side(Workload workload) noexcept;

    /** @brief Returns the unit a row of @p workload reports its time in. */
    [[nodiscard]] const char* time_unit(Workload workload) noexcept;

    /** @brief Returns the divisor that turns one sample's microseconds into the unit's value. */
    [[nodiscard]] double unit_divisor(const WorkloadShape& shape) noexcept;
} // namespace GraphRuntimes
