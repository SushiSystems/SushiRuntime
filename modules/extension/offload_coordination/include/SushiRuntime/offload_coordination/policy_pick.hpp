/**************************************************************************/
/* policy_pick.hpp                                                        */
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
 * @file policy_pick.hpp
 * @brief Declares pick_by_policy(), which finds the worker of a node no rule places.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <cstdint>
#include <optional>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/transport/transport.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        struct Node;
    }

    namespace Distributed
    {
        class OffloadPolicy;
        class WorkerDirectory;

        /**
         * @brief Takes a slot on the worker the policy names for a node.
         *
         * The policy sees the alive workers that have room and a kernel for the node's operation,
         * and is asked only when there is one. It is called under the directory's mutex.
         * @param estimated_bytes Bytes of the node's inputs, an upper bound on what crosses.
         * @return Nothing when the policy keeps the node local or names a worker it did not see.
         */
        [[nodiscard]] SUSHIRUNTIME_API std::optional<PeerID>
        pick_by_policy(WorkerDirectory& directory, OffloadPolicy& policy,
                       const Internal::Graph::Node& node, std::uint64_t estimated_bytes);
    } // namespace Distributed
} // namespace SushiRuntime
