/**************************************************************************/
/* chain_recording.hpp                                                    */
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
 * @file chain_recording.hpp
 * @brief Declares the two recordings of the chain the chain and rebuild workloads run.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <cstdint>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/graph/graph.hpp>

namespace GraphRuntimes
{
    /**
     * @brief Records @p nodes single-item kernels, the k-th setting element k + 1 of @p values
     *        to element k plus @p increment, each on its own one-element region.
     * @pre @p values holds nodes + 1 elements.
     */
    void record_chain(SushiRuntime::Graph& graph, const SushiRuntime::Buffer<std::int32_t>& values,
                      std::size_t nodes, std::int32_t increment);

    /**
     * @brief Records one kernel that copies @p nodes increments from @p given to @p handed, then
     *        the chain of record_chain(), whose k-th kernel reads its increment from element k of
     *        @p handed; no kernel captures an increment.
     * @pre @p values holds nodes + 1 elements, @p given and @p handed hold nodes each, and a
     *      kernel can read @p given.
     */
    void record_handed_chain(SushiRuntime::Graph& graph,
                             const SushiRuntime::Buffer<std::int32_t>& values,
                             const SushiRuntime::Buffer<std::int32_t>& given,
                             const SushiRuntime::Buffer<std::int32_t>& handed, std::size_t nodes);
} // namespace GraphRuntimes
