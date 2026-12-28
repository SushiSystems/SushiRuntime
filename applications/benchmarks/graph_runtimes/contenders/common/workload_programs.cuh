/**************************************************************************/
/* workload_programs.cuh                                                  */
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
 * @file workload_programs.cuh
 * @brief Declares the four workload programs every contender builds its steps from.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include "device_array.cuh"
#include "memory_kind.hpp"
#include "workload.hpp"
#include "workload_functors.cuh"
#include "workload_oracles.hpp"

namespace GraphRuntimes
{
    /**
     * @brief Holds a workload program's first failure.
     *
     * A program builds one step into a Builder, which names a Node type and offers
     * Node add(std::size_t count, const Body& body, const Node* after, std::size_t n).
     */
    class ProgramState
    {
        public:
            /** @brief Returns whether every array was placed. */
            [[nodiscard]] bool is_ready() const noexcept
            {
                return failure_.empty();
            }

            /** @brief Returns the first failure, or an empty string. */
            [[nodiscard]] const std::string& failure() const noexcept
            {
                return failure_;
            }

        protected:
            ProgramState() = default;

            ProgramState(const ProgramState&) = default;

            ProgramState(ProgramState&&) = default;

            ProgramState& operator=(const ProgramState&) = default;

            ProgramState& operator=(ProgramState&&) = default;

            ~ProgramState() = default;

            std::string failure_; /**< The first failure, or empty. */
    };

    /** @brief W1 and W4: N single-item kernels, each adding one to the previous counter. */
    class ChainProgram final : public ProgramState
    {
        public:
            /** @brief Places N + 1 zero counters. */
            ChainProgram(MemoryKind memory, const WorkloadShape& shape) : nodes_(shape.size)
            {
                static_cast<void>(
                    values_.assign(memory, std::vector<std::int32_t>(nodes_ + 1, 0), failure_));
            }

            /** @brief Sets what every kernel of the steps built from now on adds. */
            void set_increment(std::int32_t increment) noexcept
            {
                increment_ = increment;
            }

            /** @brief Builds one step: the chain. */
            template <class Builder>
            void build(Builder& builder) const
            {
                typename Builder::Node last{};
                std::int32_t* values = values_.data();
                for (std::size_t k = 0; k < nodes_; ++k)
                {
                    const AddIncrement body{values + k, values + k + 1, increment_};
                    last = builder.add(1, body, &last, k == 0 ? 0 : 1);
                }
            }

            /** @brief Returns whether the last counter equals N increments. */
            [[nodiscard]] bool output_is_expected()
            {
                const std::optional<std::vector<std::int32_t>> tail =
                    values_.download(nodes_, 1, failure_);
                return tail && (*tail)[0] == expected_chain_tail(nodes_, increment_);
            }

        private:
            std::size_t nodes_;                    /**< N. */
            DeviceArray<std::int32_t> values_;     /**< The N + 1 counters. */
            std::int32_t increment_ = K_CHAIN_INCREMENT; /**< What a kernel adds. */
    };

    /** @brief W2: W single-item branches into one single-item join that sums them. */
    class FanOutProgram final : public ProgramState
    {
        public:
            /** @brief Places the inputs, the branch outputs and the sum. */
            FanOutProgram(MemoryKind memory, const WorkloadShape& shape) : width_(shape.size)
            {
                std::vector<std::int32_t> inputs(width_);
                for (std::size_t i = 0; i < width_; ++i)
                    inputs[i] = fan_out_input(i);
                static_cast<void>(in_.assign(memory, inputs, failure_) &&
                                  branches_.assign(memory, std::vector<std::int32_t>(width_, 0),
                                                   failure_) &&
                                  sum_.assign(memory, std::vector<std::int64_t>(1, 0), failure_));
            }

            /** @brief Builds one step: the branches, then the join after all of them. */
            template <class Builder>
            void build(Builder& builder) const
            {
                std::vector<typename Builder::Node> branches(width_);
                for (std::size_t i = 0; i < width_; ++i)
                    branches[i] = builder.add(1, AddOne{in_.data() + i, branches_.data() + i},
                                              nullptr, 0);
                builder.add(1, SumAll{branches_.data(), sum_.data(), width_}, branches.data(),
                            width_);
            }

            /** @brief Returns whether the sum equals W (W + 1) / 2. */
            [[nodiscard]] bool output_is_expected()
            {
                const std::optional<std::vector<std::int64_t>> sum = sum_.download(0, 1, failure_);
                return sum && (*sum)[0] == expected_fan_out_join(width_);
            }

        private:
            std::size_t width_;                  /**< W. */
            DeviceArray<std::int32_t> in_;       /**< The W inputs. */
            DeviceArray<std::int32_t> branches_; /**< The W branch outputs. */
            DeviceArray<std::int64_t> sum_;      /**< The join's sum. */
    };

    /** @brief W3: a G by G grid of cells, each after its top and left neighbours. */
    class WavefrontProgram final : public ProgramState
    {
        public:
            /** @brief Places the grid of zero cells. */
            WavefrontProgram(MemoryKind memory, const WorkloadShape& shape) : side_(shape.size)
            {
                const std::vector<float> zeros(side_ * side_ * K_WAVEFRONT_CELL_FLOATS, 0.0f);
                static_cast<void>(grid_.assign(memory, zeros, failure_));
            }

            /** @brief Builds one step: one launch per cell, in row-major order. */
            template <class Builder>
            void build(Builder& builder) const
            {
                const std::size_t width = K_WAVEFRONT_CELL_FLOATS;
                std::vector<typename Builder::Node> cells(side_ * side_);
                for (std::size_t row = 0; row < side_; ++row)
                    for (std::size_t column = 0; column < side_; ++column)
                    {
                        const std::size_t index = row * side_ + column;
                        float* out = grid_.data() + index * width;
                        typename Builder::Node after[2] = {};
                        std::size_t count = 0;
                        if (row > 0)
                            after[count++] = cells[index - side_];
                        if (column > 0)
                            after[count++] = cells[index - 1];
                        const WavefrontCell body{row > 0 ? out - side_ * width : nullptr,
                                                 column > 0 ? out - width : nullptr, out};
                        cells[index] = builder.add(width, body, after, count);
                    }
            }

            /** @brief Returns whether every float of cell (r, c) equals r + c + 1. */
            [[nodiscard]] bool output_is_expected()
            {
                const std::size_t floats = side_ * side_ * K_WAVEFRONT_CELL_FLOATS;
                const std::optional<std::vector<float>> cells = grid_.download(0, floats, failure_);
                if (!cells)
                    return false;
                for (std::size_t e = 0; e < floats; ++e)
                {
                    const std::size_t cell = e / K_WAVEFRONT_CELL_FLOATS;
                    if ((*cells)[e] != expected_wavefront_cell(cell / side_, cell % side_))
                        return false;
                }
                return true;
            }

        private:
            std::size_t side_;        /**< G. */
            DeviceArray<float> grid_; /**< The G * G cells, row-major. */
    };

    /** @brief W5: sixteen AXPY stages, ping-ponged over two arrays after a zero input. */
    class PipelineProgram final : public ProgramState
    {
        public:
            /** @brief Places x, the zero input and the two stage arrays. */
            PipelineProgram(MemoryKind memory, const WorkloadShape& shape) : count_(shape.size)
            {
                const std::vector<float> zeros(count_, 0.0f);
                static_cast<void>(
                    x_.assign(memory, std::vector<float>(count_, K_PIPELINE_X), failure_) &&
                    start_.assign(memory, zeros, failure_) &&
                    stages_[0].assign(memory, zeros, failure_) &&
                    stages_[1].assign(memory, zeros, failure_));
            }

            /** @brief Builds one step: the sixteen stages, each after the previous one. */
            template <class Builder>
            void build(Builder& builder) const
            {
                typename Builder::Node last{};
                for (std::size_t s = 0; s < K_PIPELINE_STAGES; ++s)
                {
                    const float* in = s == 0 ? start_.data() : stages_[(s - 1) % 2].data();
                    const AxpyStage body{K_PIPELINE_ALPHA, x_.data(), in, stages_[s % 2].data()};
                    last = builder.add(count_, body, &last, s == 0 ? 0 : 1);
                }
            }

            /** @brief Returns whether every element of the last stage equals 16 alpha x. */
            [[nodiscard]] bool output_is_expected()
            {
                const DeviceArray<float>& last = stages_[(K_PIPELINE_STAGES - 1) % 2];
                const std::optional<std::vector<float>> out = last.download(0, count_, failure_);
                if (!out)
                    return false;
                for (const float value : *out)
                    if (value != expected_pipeline_output())
                        return false;
                return true;
            }

        private:
            std::size_t count_;            /**< The element count. */
            DeviceArray<float> x_;         /**< The x array. */
            DeviceArray<float> start_;     /**< The first stage's zero input. */
            DeviceArray<float> stages_[2]; /**< The ping-ponged stage outputs. */
    };
} // namespace GraphRuntimes
