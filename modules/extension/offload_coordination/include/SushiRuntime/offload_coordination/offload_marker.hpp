/**************************************************************************/
/* offload_marker.hpp                                                     */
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
 * @file offload_marker.hpp
 * @brief Declares OffloadMarker, which marks the nodes of a graph a worker may run.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>

namespace SushiRuntime
{
    class PlacementRules;

    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Distributed
    {
        class RulePlacement;
        class SharedBuffers;
        class WorkerDirectory;

        /**
         * @brief Decides at compile time which nodes may leave, and writes it into their
         *        OffloadState.
         *
         * A table in the source lists the reasons a node stays, one row and one function each; the
         * first that applies is the node's. It owns no lock.
         */
        class SUSHIRUNTIME_API OffloadMarker final
        {
            public:
                /** @brief Builds a marker over bricks that outlive it. */
                OffloadMarker(const SharedBuffers& buffers, const WorkerDirectory& directory,
                              RulePlacement& placement) noexcept;

                OffloadMarker(const OffloadMarker&) = delete;
                OffloadMarker& operator=(const OffloadMarker&) = delete;
                OffloadMarker(OffloadMarker&&) = delete;
                OffloadMarker& operator=(OffloadMarker&&) = delete;

                /**
                 * @brief Marks each node a worker may run; the body of prepare() on the seam.
                 *
                 * A node qualifies when it has an op id a worker runs or a rule that names another
                 * machine, its buffers are shared and written once, and the plan did not cut it. A
                 * remote-rule node that fails gets its UnreachableCause; the rest share one WARN.
                 * @param rules Null for none; each node's OffloadState::rules keeps it.
                 */
                void mark(SushiRuntime::span<const sushi_ptr<Internal::Graph::Node>> nodes,
                          const std::shared_ptr<const PlacementRules>& rules);

            private:
                /// @brief Names the shared buffers.
                const SharedBuffers& buffers_;

                /// @brief Tells which operations an alive worker runs.
                const WorkerDirectory& directory_;

                /// @brief Tells whether a node's rule names another machine.
                RulePlacement& placement_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
