/**************************************************************************/
/* handed_runner.cuh                                                      */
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
 * @file handed_runner.cuh
 * @brief Declares HandedRunner, which keeps one graph and hands it other values every iteration.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

#include "contender_catalog.hpp"
#include "handed_chain_program.cuh"
#include "rebuild_variant.hpp"
#include "workload_runner.hpp"

namespace GraphRuntimes
{
    /**
     * @brief Runs the rebuild workload's handed variant on a graph backend: the graph is prepared
     *        once, untimed, and every iteration writes the values, launches it and waits.
     */
    template <class Backend>
    class HandedRunner final : public WorkloadRunner
    {
        public:
            /** @brief Places the arrays and prepares the backend with the chain. */
            explicit HandedRunner(const ContenderRow& row)
                : program_(row.memory, row.workload), iterations_(row.workload.steps)
            {
                if (program_.is_ready())
                    static_cast<void>(backend_.prepare(program_));
            }

            SampleStatus run_sample() override
            {
                if (!program_.is_ready() || !backend_.failure().empty())
                    return SampleStatus::Failed;
                for (std::size_t i = 0; i < iterations_; ++i)
                {
                    program_.set_increment(chain_increment(RebuildVariant::Handed, iteration_++));
                    if (!backend_.run_step(program_) || !backend_.wait())
                        return SampleStatus::Failed;
                }
                return SampleStatus::Completed;
            }

            std::optional<double> timed_micros() const override
            {
                return std::nullopt;
            }

            bool output_is_expected() override
            {
                return program_.output_is_expected();
            }

            std::string ran_path() const override
            {
                return Backend::K_PATH;
            }

            RecordingFacts recording() const override
            {
                return {};
            }

            std::string failure() const override
            {
                return program_.failure() + backend_.failure();
            }

        private:
            HandedChainProgram program_; /**< The values and the chain. */
            Backend backend_;            /**< Who launches it. */
            std::size_t iterations_;     /**< Iterations per sample. */
            std::size_t iteration_ = 0;  /**< Iterations run so far. */
    };

    /** @brief Returns the runner of a handed row on Backend. */
    template <class Backend>
    std::unique_ptr<WorkloadRunner> make_handed_runner(const ContenderRow& row)
    {
        return std::make_unique<HandedRunner<Backend>>(row);
    }
} // namespace GraphRuntimes
