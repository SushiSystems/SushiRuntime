/**************************************************************************/
/* partition_measure.hpp                                                  */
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
 * @file partition_measure.hpp
 * @brief Declares the step drivers' calls that feed a partitioned plan's runs into its ledger and profile file.
 * @see modules/engine/coherence/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <string>

#include <SushiRuntime/graph/compiled_graph.hpp>
#include <SushiRuntime/partition_session/profile_store.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        class GraphPartition;

        /** @brief Returns whether a graph's runs are timed for its partition; false for null. */
        [[nodiscard]] bool is_measured(const GraphPartition* partition) noexcept;

        /**
         * @brief Adds a finished run of plan to the ledger of the graph's own partition session.
         * The session takes the run only when its problem is the plan in force, else counts it dropped;
         * a timed run also hands over its dispatches and its parts' times (launches to the ProfileStore).
         * @param profiles  The runtime's profiles, which take the parts' launch times.
         * @param partition The partition of the graph that ran; null for none.
         * @param seconds   Seconds the steps took on the engine's clock.
         */
        void measure_partitioned_run(Internal::Coherence::ProfileStore& profiles, const GraphPartition* partition,
                                     const Internal::Graph::CompiledGraph& plan, std::size_t steps, double seconds);

        /**
         * @brief Folds the ledger of the graph's session into the runtime's profile file, when one is set,
         *        then rebalances that session's plan; called at a horizon the graph's run passed. Only that graph
         *        rebalances; a failed write is logged and the run goes on.
         * @param profiles     The runtime's profiles, which the ledger folds into, and @p profile_file its file.
         * @param partition    The partition of the graph that ran; null for none.
         * @see docs/design/GLOBAL_HANDLE/PARTITIONING.md
         */
        void fold_partition_ledger(Internal::Coherence::ProfileStore& profiles, const std::string& profile_file,
                                   const GraphPartition* partition);
    } // namespace Detail
} // namespace SushiRuntime
