/**************************************************************************/
/* graph.hpp                                                              */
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
 * @file graph.hpp
 * @brief Declares Graph, the fluent builder that records tasks and runs them.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <memory>
#include <string>
#include <utility>

#include <SushiRuntime/api/detail/node_description.hpp>
#include <SushiRuntime/api/detail/plan.hpp>
#include <SushiRuntime/api/detail/step_machinery.hpp>
#include <SushiRuntime/api/detail/step_run.hpp>
#include <SushiRuntime/api/graph/plan_view.hpp>
#include <SushiRuntime/api/graph/plumbing/builder_surface.hpp>
#include <SushiRuntime/api/graph/plumbing/plan_cache.hpp>
#include <SushiRuntime/api/graph/plumbing/step_driver.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/graph/run_handle.hpp>
#include <SushiRuntime/context/context_handle.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/error_translation.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/report/run_report.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief Grants the registration index tests a friend seam onto the graph's plan. */
        struct RegistrationIndexTestAccess;

        /** @brief Grants the node event record tests a friend seam onto the graph's plan. */
        struct NodeEventRecordsTestAccess;
        struct PlanLabelsTestAccess;
    } // namespace Detail

    /**
     * @brief A chainable graph of rules built fluently, then run.
     *
     * Every add() overload appends one rule and returns *this so calls chain. Obtain one
     * from Runtime::graph(). A graph moves and does not copy; the source of a move is left
     * empty on the same runtime and can be built and run again.
     * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
     */
    class Graph : public Detail::BuilderSurface<Graph>,
                  public Detail::StepDriver<Graph>,
                  private Detail::PlanCache
    {
        public:
            /**
             * @brief Takes over another graph's rules and compiled plan.
             * @param other Left empty on the same runtime: size() and compile_count() are zero.
             * @pre No step started with run_async() on other is pending.
             */
            Graph(Graph&& other) noexcept
                : BuilderSurface<Graph>(std::move(other)),
                  StepDriver<Graph>(std::move(other)),
                  PlanCache(std::move(other)),
                  context_(other.context_),
                  recorder_(std::move(other.recorder_))
            {
            }

            /**
             * @brief Replaces this graph's rules and plan with another's.
             * @param other Left empty on the same runtime: size() and compile_count() are zero.
             * @pre No step started with run_async() on either graph is pending.
             */
            Graph& operator=(Graph&& other) noexcept
            {
                if (this != &other)
                {
                    StepDriver<Graph>::operator=(std::move(other));
                    PlanCache::operator=(std::move(other));
                    context_ = other.context_;
                    recorder_ = std::move(other.recorder_);
                }
                return *this;
            }

            Graph(const Graph&) = delete;
            Graph& operator=(const Graph&) = delete;

            /**
             * @brief Waits for a step started with run_async() and still pending, then frees
             *        the rules and the plan.
             * @see modules/surface/api/include/SushiRuntime/api/graph/plumbing/README.md
             */
            ~Graph()
            {
                // The plan and the recorder are alive here and gone in a base destructor.
                end_pending_step();
            }

            /** @brief Returns the recorder this graph's rules are recorded on. */
            [[nodiscard]] Recorder& recorder() noexcept { return recorder_; }

            /** @brief Returns the recorder this graph's rules are recorded on, read-only. */
            [[nodiscard]] const Recorder& recorder() const noexcept { return recorder_; }

            /**
             * @brief Forgets every rule and frees every operand the compiled plan's task bodies
             *        captured; an equal recording made next runs on the kept plan.
             * @pre No step started with run_async() on this graph is pending.
             */
            void clear()
            {
                recorder_.clear();
                PlanCache::discard();
            }

            /** @brief Stands for "this rule has no index yet". */
            static constexpr std::uint32_t K_NO_REGISTRATION = Detail::K_NO_REGISTRATION;

            /**
             * @brief Returns the registration index the rule at position rule took.
             * @param rule Position in add() order, below size(); last_rule() gives the newest.
             * @return The index every node of the rule reports under, or K_NO_REGISTRATION when
             *        rule is out of range or nothing compiled yet.
             * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
             */
            [[nodiscard]] std::uint32_t rule_registration(std::size_t rule) const noexcept
            {
                return registration_of(rule);
            }

            /**
             * @brief Returns a copy of what the plan orders, building the plan when none is
             *        current.
             * @return One entry per recorded node in recording order, or the Error compile()
             *         returns.
             * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
             */
            [[nodiscard]] Result<PlanView> plan() noexcept
            {
                Result<void> compiled = compile();
                if (!compiled)
                    return make_error(std::move(compiled.error()));

                PlanView copied;
                Result<void> described = Detail::translate_exceptions(
                    ErrorCode::CompileFailed, [this, &copied]() { copied = describe_plan(); });
                if (!described)
                    return make_error(std::move(described.error()));
                return copied;
            }

            using PlanCache::compile_count;

            /**
             * @brief Returns how many runs kept the plan for a recording of equal shape, made
             *        after clear(), and ran its nodes with the new work.
             */
            using PlanCache::reuse_count;

            /**
             * @brief Returns how many plan builds ran the coherence planner; a build on a runtime
             *        with two devices or more plans the copies its nodes need.
             *
             * A plan whose copy plan is steady runs again with no planner call; one that is not
             * steady is built again at the next run.
             */
            using PlanCache::coherence_plan_count;
            using PlanCache::id;
            using PlanCache::partition_report;

            /**
             * @brief Names this graph in a profile, so spans of two graphs of one runtime are told apart.
             *
             * The next plan build copies the label; a changed label forces no rebuild. May be called before
             * or between runs.
             * @see modules/surface/api/include/SushiRuntime/api/graph/README.md
             */
            void set_label(std::string label) { PlanCache::set_label(std::move(label)); }

        private:
            friend class Runtime;
            // The driver reaches the plan, the hooks and the checks below, and nothing else.
            friend class Detail::StepDriver<Graph>;
            friend struct Detail::RegistrationIndexTestAccess;
            friend struct Detail::NodeEventRecordsTestAccess;
            friend struct Detail::PlanLabelsTestAccess;

            /** @brief Error text of a run started with nothing recorded. */
            static constexpr const char* K_NOTHING_TO_RUN = "Graph has no rule to run.";

            /** @brief Error text of a run whose recorded handle was freed. */
            static constexpr const char* K_DANGLING_RESOURCE =
                "Graph references a Buffer/State freed before the run.";

            explicit Graph(ContextHandle context)
                : context_(std::move(context)), recorder_(context_)
            {
            }

            /** @brief Returns the runtime whose engine runs this graph. */
            const ContextHandle& run_context() const noexcept { return context_; }

            /** @brief Returns whether any node has been recorded. */
            [[nodiscard]] bool has_work() const noexcept
            {
                return recorder_.node_count() != 0;
            }

            /** @brief Returns whether any recorded handle's allocation has been freed. */
            [[nodiscard]] bool has_dangling_resource() const noexcept
            {
                return recorder_.has_dangling_resource();
            }

            /** @brief Returns the first refused recording, or null when there is none. */
            [[nodiscard]] const Error* recording_refusal() const noexcept
            {
                return recorder_.refusal();
            }

            /** @brief Returns whether the plan must be built before the next step. */
            [[nodiscard]] bool plan_is_stale() const noexcept { return stale(recorder_, context_); }

            /** @brief Builds the plan from the recorder, or returns why it has none. */
            [[nodiscard]] Result<void> rebuild_plan() { return build(recorder_, context_); }

            /** @brief Returns success: a built plan needs no further preparation. */
            [[nodiscard]] Result<void> prepare_run() noexcept { return {}; }

            /** @brief Returns the plan a step runs. */
            [[nodiscard]] Detail::Plan* run_plan() noexcept { return compiled_plan(); }

            /** @brief Returns the partition whose session measures this graph's runs; null before the first build. */
            [[nodiscard]] const Detail::GraphPartition* run_partition() const noexcept { return graph_partition(); }

            /** @brief Returns the per-step hooks of the recorded nodes. */
            [[nodiscard]] const Detail::StepMachinery& run_steps() const noexcept
            {
                return recorder_.steps();
            }

            /** @brief Restores the plan's per-run state before a step. */
            void rearm_plan() noexcept { rearm(); }

            /** @brief Returns true: a plan that classifies as a chain may run as one. */
            [[nodiscard]] bool may_chain() const noexcept { return true; }

            /** @brief The runtime this graph runs on. */
            ContextHandle context_;

            /** @brief Owns the recorded nodes, their scratch and their per-step hooks. */
            Recorder recorder_;
    };
} // namespace SushiRuntime
