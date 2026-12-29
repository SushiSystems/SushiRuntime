/**************************************************************************/
/* handed_chain_program.cuh                                               */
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
 * @file handed_chain_program.cuh
 * @brief Declares HandedChainProgram, the chain whose first kernel hands the others their values.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <cstdint>
#include <optional>
#include <vector>

#include "device_array.cuh"
#include "memory_kind.hpp"
#include "pinned_array.cuh"
#include "workload.hpp"
#include "workload_functors.cuh"
#include "workload_oracles.hpp"
#include "workload_programs.cuh"

namespace GraphRuntimes
{
    /**
     * @brief W4's handed variant: a kernel of N items copies the values the host wrote to device
     *        memory, then each of N single-item kernels adds its own to the previous counter.
     */
    class HandedChainProgram final : public ProgramState
    {
        public:
            /** @brief Places N + 1 zero counters, the host's values and the kernels' copy. */
            HandedChainProgram(MemoryKind memory, const WorkloadShape& shape) : nodes_(shape.size)
            {
                const bool placed =
                    values_.assign(memory, std::vector<std::int32_t>(nodes_ + 1, 0), failure_) &&
                    handed_.assign(memory, std::vector<std::int32_t>(nodes_, 0), failure_) &&
                    given_.allocate(nodes_, failure_);
                if (placed)
                    set_increment(K_CHAIN_INCREMENT);
            }

            /**
             * @brief Writes what every kernel of the next step adds.
             * @pre The device runs no step of this program.
             */
            void set_increment(std::int32_t increment) noexcept
            {
                increment_ = increment;
                std::fill_n(given_.data(), nodes_, increment);
            }

            /** @brief Builds one step: the copy, then the chain. */
            template <class Builder>
            void build(Builder& builder) const
            {
                typename Builder::Node last =
                    builder.add(nodes_, CopyValue{given_.data(), handed_.data()}, nullptr, 0);
                std::int32_t* values = values_.data();
                for (std::size_t k = 0; k < nodes_; ++k)
                {
                    const AddHandedValue body{values + k, values + k + 1, handed_.data() + k};
                    last = builder.add(1, body, &last, 1);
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
            std::size_t nodes_;                /**< N. */
            DeviceArray<std::int32_t> values_; /**< The N + 1 counters. */
            DeviceArray<std::int32_t> handed_; /**< The values the chain reads. */
            PinnedArray<std::int32_t> given_;  /**< The values the host writes. */
            std::int32_t increment_ = K_CHAIN_INCREMENT; /**< What a kernel adds. */
    };
} // namespace GraphRuntimes
