/**************************************************************************/
/* program_runners.cuh                                                    */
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
 * @file program_runners.cuh
 * @brief Declares the runners that drive a workload program on one contender's backend.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <memory>
#include <optional>
#include <string>

#include "call_shape.hpp"
#include "contender_catalog.hpp"
#include "rebuild_variant.hpp"
#include "workload.hpp"
#include "workload_programs.cuh"
#include "workload_runner.hpp"
#include "workload_table.hpp"

namespace GraphRuntimes
{
    /**
     * @brief Runs the steps of one program on one backend, prepared once outside timing.
     *
     * A Backend names K_PATH and offers prepare(program), run_step(program), wait() and
     * failure(); a graph backend builds in prepare and launches in run_step, a stream backend
     * builds, which launches, in run_step.
     */
    template <class Program, class Backend>
    class StepRunner final : public WorkloadRunner
    {
        public:
            /** @brief Places the program's arrays and prepares the backend with it. */
            explicit StepRunner(const ContenderRow& row)
                : program_(row.memory, row.workload), shape_(row.shape),
                  steps_(row.workload.steps)
            {
                if (program_.is_ready())
                    static_cast<void>(backend_.prepare(program_));
            }

            SampleStatus run_sample() override
            {
                if (!program_.is_ready() || !backend_.failure().empty())
                    return SampleStatus::Failed;
                for (std::size_t i = 0; i < steps_; ++i)
                {
                    if (!backend_.run_step(program_))
                        return SampleStatus::Failed;
                    if (shape_ == CallShape::Each && !backend_.wait())
                        return SampleStatus::Failed;
                }
                if (shape_ == CallShape::Steps && !backend_.wait())
                    return SampleStatus::Failed;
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
            Program program_;  /**< The arrays and the step. */
            Backend backend_;  /**< Who runs the step. */
            CallShape shape_;  /**< How a sample runs. */
            std::size_t steps_; /**< Steps per sample. */
    };

    /**
     * @brief Runs the rebuild workload: every iteration builds the chain anew on a graph
     *        backend, from nothing for Rebuild or by updating the executable for Reuse and
     *        Update, then launches it and waits.
     */
    template <class Backend, RebuildVariant Variant>
    class RebuildRunner final : public WorkloadRunner
    {
        public:
            /** @brief Places the counters. */
            explicit RebuildRunner(const ContenderRow& row)
                : program_(row.memory, row.workload), iterations_(row.workload.steps)
            {

            }

            SampleStatus run_sample() override
            {
                if (!program_.is_ready())
                    return SampleStatus::Failed;
                for (std::size_t i = 0; i < iterations_; ++i)
                {
                    program_.set_increment(chain_increment(Variant, iteration_++));
                    if (!rebuild() || !backend_.run_step(program_) || !backend_.wait())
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
            /** @brief Builds the executable of this iteration. */
            bool rebuild()
            {
                if constexpr (Variant == RebuildVariant::Rebuild)
                    return backend_.prepare(program_);
                else
                    return backend_.refresh(program_);
            }

            ChainProgram program_;   /**< The counters and the chain. */
            Backend backend_;        /**< Who builds and runs it. */
            std::size_t iterations_; /**< Iterations per sample. */
            std::size_t iteration_ = 0; /**< Iterations run so far. */
    };

    /** @brief Pairs a stepped workload with the maker of its runner. */
    struct StepRunnerMaker
    {
        Workload workload;                                             /**< The workload. */
        std::unique_ptr<WorkloadRunner> (*make)(const ContenderRow&); /**< Makes its runner. */
    };

    /** @brief Returns the runner of @p row, a row of Program's workload, on Backend. */
    template <class Program, class Backend>
    std::unique_ptr<WorkloadRunner> make_program_runner(const ContenderRow& row)
    {
        return std::make_unique<StepRunner<Program, Backend>>(row);
    }

    /**
     * @brief Returns the runner of a stepped row on Backend; a new stepped workload is one more
     *        row of the table.
     * @pre The row's workload is not the rebuild workload, whose rows make_rebuild_runner makes.
     */
    template <class Backend>
    std::unique_ptr<WorkloadRunner> make_step_runner(const ContenderRow& row)
    {
        static constexpr StepRunnerMaker K_MAKERS[] = {
            {Workload::Chain, &make_program_runner<ChainProgram, Backend>},
            {Workload::FanOut, &make_program_runner<FanOutProgram, Backend>},
            {Workload::Wavefront, &make_program_runner<WavefrontProgram, Backend>},
            {Workload::Pipeline, &make_program_runner<PipelineProgram, Backend>},
        };
        return row_of(K_MAKERS, row.workload.workload).make(row);
    }

    /** @brief Returns the runner of a rebuild row on Backend in Variant. */
    template <class Backend, RebuildVariant Variant>
    std::unique_ptr<WorkloadRunner> make_rebuild_runner(const ContenderRow& row)
    {
        return std::make_unique<RebuildRunner<Backend, Variant>>(row);
    }
} // namespace GraphRuntimes
