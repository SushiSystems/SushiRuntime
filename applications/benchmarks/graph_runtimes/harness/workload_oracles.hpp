/**************************************************************************/
/* workload_oracles.hpp                                                   */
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
 * @file workload_oracles.hpp
 * @brief Declares the inputs and expected outputs every runtime's workload is checked against.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace GraphRuntimes
{
    /** @brief What a chain's kernel adds to the value before it, outside W4's update rows. */
    constexpr std::int32_t K_CHAIN_INCREMENT = 1;

    /**
     * @brief Returns the value the last buffer of a chain of @p nodes holds after a step whose
     *        kernels each add @p increment.
     */
    [[nodiscard]] std::int32_t expected_chain_tail(std::size_t nodes,
                                                   std::int32_t increment) noexcept;

    /** @brief Returns the input element @p index of the fan-out workload. */
    [[nodiscard]] std::int32_t fan_out_input(std::size_t index) noexcept;

    /** @brief Returns the join of a fan-out of @p width after any step. */
    [[nodiscard]] std::int64_t expected_fan_out_join(std::size_t width) noexcept;

    /**
     * @brief Returns the value every float of wavefront cell (@p row, @p column) holds after any
     *        step: the larger neighbour plus one, with zero outside the grid.
     */
    [[nodiscard]] float expected_wavefront_cell(std::size_t row, std::size_t column) noexcept;

    /** @brief Scale of the pipeline's AXPY stages; exact in float with the inputs below. */
    constexpr float K_PIPELINE_ALPHA = 2.0f;

    /** @brief Value of every element of the pipeline's x array. */
    constexpr float K_PIPELINE_X = 1.0f;

    /** @brief Returns the value every element holds after the sixteen stages of one step. */
    [[nodiscard]] float expected_pipeline_output() noexcept;
} // namespace GraphRuntimes
