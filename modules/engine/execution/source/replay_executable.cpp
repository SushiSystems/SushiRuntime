/**************************************************************************/
/* replay_executable.cpp                                                  */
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
 * @file replay_executable.cpp
 * @brief Implements ReplayExecutable, the finalized side of a recording.
 * @author Mustafa Garip
 * @see modules/engine/execution/source/chain_replay.md
 */

#include "replay_executable.hpp"

#if SR_HAS_SYCL_GRAPH

#include <vector>

#include <sycl/sycl.hpp>

#include <SushiRuntime/profile/profile.hpp>

namespace SushiRuntime
{
    namespace Internal::Execution
    {
        ReplayExecutable::ReplayExecutable(const sycl::queue& queue,
                                           const std::vector<Internal::Graph::Node*>& order)
            : words_(queue, order)
        {

        }

        void ReplayExecutable::rebind(const std::vector<Internal::Graph::Node*>& order)
        {
            words_.rebind(order);
        }

        void ReplayExecutable::finalize(const ModifiableGraph& graph, bool updatable, Profile::Collector& collector)
        {
            SR_ZONE(collector, "chain.finalize");
            if (updatable)
                executable_.emplace(graph.finalize({GraphExtension::property::graph::updatable{}}));
            else
                executable_.emplace(graph.finalize());
        }

        void ReplayExecutable::update(const ModifiableGraph& graph, Profile::Collector& collector)
        {
            SR_ZONE(collector, "chain.update");
            executable_->update(graph);
        }

        void ReplayExecutable::submit(sycl::queue& queue)
        {
            words_.upload(queue);
            GraphExtension::execute_graph(queue, *executable_);
        }

    } // namespace Execution
} // namespace SushiRuntime

#endif // SR_HAS_SYCL_GRAPH
