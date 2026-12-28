/**************************************************************************/
/* runs_in_flight.hpp                                                     */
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
 * @file runs_in_flight.hpp
 * @brief Declares RunsInFlight, which names the plan in flight that writes a buffer.
 * @author Mustafa Garip
 * @see modules/engine/execution/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <optional>
#include <string>
#include <thread>
#include <utility>
#include <vector>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/handle/global_handle.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct CompiledGraph;
        struct Node;
    } // namespace Internal::Graph

    namespace Internal::Execution
    {
        /** @brief Says whether the step drivers of this build list their runs. */
        inline constexpr bool K_LISTS_RUNS_IN_FLIGHT = SR_ENABLE_ASSERTIONS != 0;

        /** @brief Names the call that tells whether a run swaps the two fields of a State. */
        struct StateAdvances
        {
            /** @brief Handed back to call. */
            const void* owner = nullptr;

            /** @brief Takes the owner and the State's view. */
            bool (*call)(const void* owner, const void* view) = nullptr;
        };

        /** @brief Names the call that tells whether a submitted run has ended. */
        struct RunEnd
        {
            /** @brief Handed back to call. */
            void* owner = nullptr;

            /** @brief Takes the owner; any thread calls it. */
            bool (*call)(void* owner) = nullptr;
        };

        /** @brief Names one plan of a run; the plan and the owners outlive the run. */
        struct PlanInFlight
        {
            /** @brief The plan; its nodes hold what it writes. */
            const Internal::Graph::CompiledGraph* plan = nullptr;

            /** @brief Knows the States the plan steps. */
            StateAdvances states{};

            /** @brief Whether the run may take a second step. */
            bool repeats = false;

            /** @brief Tells whether a submitted run has ended; a driven run names none. */
            RunEnd ended{};
        };

        /** @brief Describes one host access: the buffer, its State and its call site. */
        struct HostTouch
        {
            GlobalHandle buffer;              /**< The buffer touched. */
            const void* state_view = nullptr; /**< View of the State it is a field of, or null. */
            const char* file = "";            /**< File of the caller; a string literal. */
            int line = 0;                     /**< Line of the caller. */
        };

        /** @brief Names the graph and the node that write a buffer. */
        struct WriterInFlight
        {
            std::string graph_label;    /**< The graph's label; empty for none. */
            std::uint64_t graph_id = 0; /**< The graph's id; 0 for none. */
            std::string node;           /**< The writing node's name; empty for a State's rule. */
        };

        /**
         * @brief Lists the plans whose runs are in flight on one context and answers which of them
         *        writes a buffer, from the regions the plan's nodes declare.
         *
         * Every member may be called from any thread.
         * @see modules/engine/execution/README.md
         */
        class SUSHIRUNTIME_API RunsInFlight final
        {
            public:
                /** @brief Lists no run. */
                RunsInFlight() = default;

                RunsInFlight(const RunsInFlight&) = delete;
                RunsInFlight& operator=(const RunsInFlight&) = delete;

                /** @brief Lists a run the calling thread drives until it ends. */
                void add_driven(const PlanInFlight& plan);

                /** @brief Drops the run the calling thread listed last with add_driven(). */
                void remove_driven() noexcept;

                /** @brief Makes room for @p plans more, so add_submitted() allocates nothing. */
                void reserve(std::size_t plans);

                /**
                 * @brief Lists a plan of the submitted run.
                 * @pre reserve() made room for it, the run was started, and plan.ended names a
                 *        call.
                 */
                void add_submitted(const PlanInFlight& plan) noexcept;

                /** @brief Drops every plan add_submitted() listed. */
                void remove_submitted() noexcept;

                /** @brief Returns whether no run is listed; takes no lock. */
                [[nodiscard]] bool is_empty() const noexcept
                {
                    return count_.load(std::memory_order_acquire) == 0;
                }

                /**
                 * @brief Returns the writer a host access of the calling thread meets.
                 * @return Nothing when no run writes the buffer, when the calling thread drives the
                 *         run, or when this run met an access from the same call site before.
                 */
                [[nodiscard]] std::optional<WriterInFlight> first_conflict(const HostTouch& touch);

            private:
                /** @brief Holds one listed plan and what the accesses during its run asked for. */
                struct Entry
                {
                    /** @brief The plan. */
                    PlanInFlight run;

                    /** @brief The thread that drives the run; no thread for a submitted run. */
                    std::thread::id driver;

                    /** @brief The buffers the plan writes, sorted, each with its node. */
                    std::vector<std::pair<GlobalHandle, const Internal::Graph::Node*>> written;

                    /** @brief Whether written is filled. */
                    bool indexed = false;

                    /** @brief The accesses already returned. */
                    std::vector<HostTouch> reported;
                };

                /** @brief Returns an enabled node of the plan that writes @p buffer, or null. */
                [[nodiscard]] static const Internal::Graph::Node* writer_of(Entry& entry,
                                                                            GlobalHandle buffer);

                /** @brief Notes @p touch and returns whether it is the first of its site. */
                [[nodiscard]] static bool is_first(Entry& entry, const HostTouch& touch);

                /** @brief Appends an entry and publishes the new count. */
                void append(const PlanInFlight& plan, std::thread::id driver);

                /** @brief Guards entries_. */
                std::mutex mutex_;

                /** @brief The listed plans, in the order they were added. */
                std::vector<Entry> entries_;

                /** @brief Size of entries_, read before the lock is taken. */
                std::atomic<std::size_t> count_{0};
        };
    } // namespace Internal::Execution
} // namespace SushiRuntime
