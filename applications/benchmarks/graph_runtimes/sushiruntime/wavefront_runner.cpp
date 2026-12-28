/**************************************************************************/
/* wavefront_runner.cpp                                                   */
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
 * @file wavefront_runner.cpp
 * @brief Runs the wavefront workload, W3, on SushiRuntime.
 * @author Mustafa Garip
 */

#include <optional>
#include <string>
#include <vector>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>

#include "graph_session.hpp"
#include "workload_oracles.hpp"
#include "workload_runners.hpp"

namespace GraphRuntimes
{
    namespace
    {
        /**
         * @brief Replays a G by G grid of cells, each a region of one array, each cell set to
         *        the larger of its top and left neighbours plus one.
         */
        class WavefrontRunner final : public WorkloadRunner
        {
            public:
                /** @brief Places the grid and records one rule per cell in row-major order. */
                explicit WavefrontRunner(const RowSetup& setup)
                    : session_(setup.path, setup.memory, setup.device, setup.replay),
                      shape_(setup.shape),
                      workload_(setup.workload)
                {
                    const std::size_t g = workload_.size;
                    std::optional<SushiRuntime::Buffer<float>> grid = session_.filled_buffer(
                        std::vector<float>(g * g * K_WAVEFRONT_CELL_FLOATS, 0.0f));
                    if (!grid)
                        return;
                    grid_ = std::move(*grid);
                    for (std::size_t row = 0; row < g; ++row)
                        for (std::size_t column = 0; column < g; ++column)
                            record_cell(row, column);
                }

                SampleStatus run_sample() override
                {
                    return session_.run(shape_, workload_.steps);
                }

                std::optional<double> timed_micros() const override
                {
                    return std::nullopt;
                }

                bool output_is_expected() override
                {
                    const std::size_t g = workload_.size;
                    const std::optional<std::vector<float>> cells =
                        session_.read_back(grid_, {0, g * g * K_WAVEFRONT_CELL_FLOATS});
                    if (!cells)
                        return false;
                    for (std::size_t e = 0; e < cells->size(); ++e)
                    {
                        const std::size_t cell = e / K_WAVEFRONT_CELL_FLOATS;
                        if ((*cells)[e] != expected_wavefront_cell(cell / g, cell % g))
                            return false;
                    }
                    return true;
                }

                std::string ran_path() const override
                {
                    return session_.ran_path();
                }

                RecordingFacts recording() const override
                {
                    return session_.recording();
                }

                std::string failure() const override
                {
                    return session_.failure();
                }

            private:
                /** @brief Returns the region of cell (@p row, @p column). */
                SushiRuntime::BufferRegion cell(std::size_t row, std::size_t column) const
                {
                    const std::size_t index = row * workload_.size + column;
                    return grid_.region({index * K_WAVEFRONT_CELL_FLOATS, K_WAVEFRONT_CELL_FLOATS});
                }

                /** @brief Returns what cell (@p row, @p column) reads: the neighbours it has. */
                SushiRuntime::Reads neighbours(std::size_t row, std::size_t column) const
                {
                    if (row > 0 && column > 0)
                        return SushiRuntime::Reads(cell(row - 1, column), cell(row, column - 1));
                    if (row > 0)
                        return SushiRuntime::Reads(cell(row - 1, column));
                    if (column > 0)
                        return SushiRuntime::Reads(cell(row, column - 1));
                    return SushiRuntime::Reads{};
                }

                /** @brief Records the rule of cell (@p row, @p column). */
                void record_cell(std::size_t row, std::size_t column)
                {
                    float* base = grid_.data();
                    const std::size_t g = workload_.size;
                    const std::size_t width = K_WAVEFRONT_CELL_FLOATS;
                    float* out = base + (row * g + column) * width;
                    const float* top = row > 0 ? out - g * width : nullptr;
                    const float* left = column > 0 ? out - width : nullptr;
                    session_.graph().add(width, neighbours(row, column),
                                         SushiRuntime::Writes(cell(row, column)),
                                         [top, left, out](std::size_t i)
                                         {
                                             const float above = top != nullptr ? top[i] : 0.0f;
                                             const float before = left != nullptr ? left[i] : 0.0f;
                                             out[i] = (above > before ? above : before) + 1.0f;
                                         });
                }

                GraphSession session_;              /**< The runtime and its graph. */
                CallShape shape_;                   /**< How a sample runs. */
                WorkloadShape workload_;            /**< G and the steps. */
                SushiRuntime::Buffer<float> grid_;  /**< The G * G cells, row-major. */
        };
    } // namespace

    std::unique_ptr<WorkloadRunner> make_wavefront_runner(const RowSetup& setup)
    {
        return std::make_unique<WavefrontRunner>(setup);
    }
} // namespace GraphRuntimes
