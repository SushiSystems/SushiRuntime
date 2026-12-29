/**************************************************************************/
/* chain_recording.cpp                                                    */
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
 * @file chain_recording.cpp
 * @brief Records the chain the chain and rebuild workloads run.
 * @author Mustafa Garip
 */

#include "chain_recording.hpp"

#include <SushiRuntime/api/vocabulary/dependencies.hpp>

namespace GraphRuntimes
{
    void record_chain(SushiRuntime::Graph& graph, const SushiRuntime::Buffer<std::int32_t>& values,
                      std::size_t nodes, std::int32_t increment)
    {
        std::int32_t* base = values.data();
        for (std::size_t k = 0; k < nodes; ++k)
        {
            const std::int32_t* in = base + k;
            std::int32_t* out = base + k + 1;
            graph.add(std::size_t{1}, SushiRuntime::Reads(values.region({k, 1})),
                      SushiRuntime::Writes(values.region({k + 1, 1})),
                      [in, out, increment](std::size_t) { out[0] = in[0] + increment; });
        }
    }

    void record_handed_chain(SushiRuntime::Graph& graph,
                             const SushiRuntime::Buffer<std::int32_t>& values,
                             const SushiRuntime::Buffer<std::int32_t>& given,
                             const SushiRuntime::Buffer<std::int32_t>& handed, std::size_t nodes)
    {
        const std::int32_t* source = given.data();
        std::int32_t* block = handed.data();
        graph.add(nodes, SushiRuntime::Reads(given), SushiRuntime::Writes(handed),
                  [source, block](std::size_t k) { block[k] = source[k]; });

        std::int32_t* base = values.data();
        for (std::size_t k = 0; k < nodes; ++k)
        {
            const std::int32_t* in = base + k;
            const std::int32_t* increment = block + k;
            std::int32_t* out = base + k + 1;
            graph.add(std::size_t{1},
                      SushiRuntime::Reads(values.region({k, 1}), handed.region({k, 1})),
                      SushiRuntime::Writes(values.region({k + 1, 1})),
                      [in, out, increment](std::size_t) { out[0] = in[0] + increment[0]; });
        }
    }
} // namespace GraphRuntimes
