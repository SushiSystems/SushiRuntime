/**************************************************************************/
/* workload_oracles.cpp                                                   */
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
 * @file workload_oracles.cpp
 * @brief Implements the inputs and expected outputs of the comparison's workloads.
 * @author Mustafa Garip
 */

#include "workload_oracles.hpp"

#include "workload.hpp"

namespace GraphRuntimes
{
    std::int32_t expected_chain_tail(std::size_t nodes, std::int32_t increment) noexcept
    {
        return static_cast<std::int32_t>(nodes) * increment;
    }

    std::int32_t fan_out_input(std::size_t index) noexcept
    {
        return static_cast<std::int32_t>(index);
    }

    std::int64_t expected_fan_out_join(std::size_t width) noexcept
    {
        // Each branch adds one to its input index, and the join sums every branch.
        const std::int64_t w = static_cast<std::int64_t>(width);
        return w * (w + 1) / 2;
    }

    float expected_wavefront_cell(std::size_t row, std::size_t column) noexcept
    {
        return static_cast<float>(row + column + 1);
    }

    float expected_pipeline_output() noexcept
    {
        // Each stage adds alpha * x to the previous stage's output, which starts at zero.
        return K_PIPELINE_ALPHA * K_PIPELINE_X * static_cast<float>(K_PIPELINE_STAGES);
    }
} // namespace GraphRuntimes
