/**************************************************************************/
/* split_stage.hpp                                                        */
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
 * @file split_stage.hpp
 * @brief Declares SplitStage, which of a split node's commands one dispatch submits.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /** @brief Names which commands of a split node one dispatch submits: its parts, its fold, or both. */
        enum class SplitStage : std::uint8_t
        {
            PartsAndJoin, /**< The parts, then the join in the same dispatch; every part shares one memory space. */
            Parts,        /**< The parts alone; a fold node that the coherence plan orders after them folds. */
            Join          /**< The fold alone, over the whole axis, on the one device of the dispatch. */
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
