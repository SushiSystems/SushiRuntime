/**************************************************************************/
/* recorded_nodes.hpp                                                     */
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
 * @file recorded_nodes.hpp
 * @brief Declares RecordedNodes, the read-only view of a Recorder's nodes the plan builders read.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
 */

#pragma once

#include <vector>

#include <SushiRuntime/api/detail/node_spec.hpp>
#include <SushiRuntime/context/context_handle.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /**
         * @brief Views a Recorder's nodes, rule names and runtime, read-only, for as long as it lives.
         * @see modules/surface/api/include/SushiRuntime/api/detail/README.md
         */
        struct RecordedNodes
        {
            const std::vector<NodeSpec>& specs;         /**< The recorded nodes, in recording order. */
            const std::vector<const char*>& rule_names; /**< One name per rule; null for the default. */
            const ContextHandle& context;               /**< The runtime the nodes were recorded on. */
        };
    } // namespace Detail
} // namespace SushiRuntime
