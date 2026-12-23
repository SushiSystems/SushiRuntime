/**************************************************************************/
/* sink_part_end.cpp                                                      */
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
 * @file sink_part_end.cpp
 * @brief Defines SinkPartEnd.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#include <SushiRuntime/offload_coordination/sink_part_end.hpp>

#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        void SinkPartEnd::bind(Internal::Graph::PartSink& sink) noexcept
        {
            sink_.store(&sink, std::memory_order_release);
        }

        Internal::Graph::PartSink* SinkPartEnd::sink() const noexcept
        {
            return sink_.load(std::memory_order_acquire);
        }

        void SinkPartEnd::complete(Internal::Graph::Node& node)
        {
            sink()->complete_part(node);
        }

        void SinkPartEnd::rerun(Internal::Graph::Node& node, std::size_t part)
        {
            sink()->rerun_part(node, part);
        }

        void SinkPartEnd::fail(Internal::Graph::Node& node, Error error)
        {
            sink()->fail_part(node, std::move(error));
        }
    } // namespace Distributed
} // namespace SushiRuntime
