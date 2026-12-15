/**************************************************************************/
/* runtime_path.hpp                                                       */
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
 * @file runtime_path.hpp
 * @brief Declares RuntimePath, the execution layer a SushiRuntime row asks for.
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

namespace GraphRuntimes
{
    /** @brief Names the execution layer a SushiRuntime row asks for. */
    enum class RuntimePath : std::uint8_t
    {
        Scheduler, /**< RuntimeConfig::force_scheduler: layer 0. */
        Chain,     /**< The default graph: layer 1 when the plan chains. */
        Replay     /**< Graph::allow_replay(true): layer 2 when the plan records. */
    };

    /** @brief Lists the three paths in table order. */
    constexpr RuntimePath K_RUNTIME_PATHS[] = {RuntimePath::Scheduler, RuntimePath::Chain,
                                               RuntimePath::Replay};

    /** @brief Returns the name a path has on the command line and in the CSV. */
    [[nodiscard]] inline const char* runtime_path_name(RuntimePath path) noexcept
    {
        switch (path)
        {
            case RuntimePath::Scheduler:
                return "scheduler";
            case RuntimePath::Chain:
                return "chain";
            case RuntimePath::Replay:
                break;
        }
        return "replay";
    }
} // namespace GraphRuntimes
