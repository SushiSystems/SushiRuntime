/**************************************************************************/
/* call_shape.hpp                                                         */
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
 * @file call_shape.hpp
 * @brief Declares CallShape, how a sample hands its steps to the runtime and waits for them.
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

namespace GraphRuntimes
{
    /** @brief Says how a sample hands its steps to the runtime and waits for them. */
    enum class CallShape : std::uint8_t
    {
        Steps, /**< Every step submitted, then one wait: run(steps), or k launches and a sync. */
        Each   /**< One submit and one wait per step: run(1) in a loop, or launch and sync. */
    };

    /** @brief Returns the name a call shape has on the command line and in the CSV. */
    [[nodiscard]] inline const char* call_shape_name(CallShape shape) noexcept
    {
        return shape == CallShape::Steps ? "steps" : "each";
    }
} // namespace GraphRuntimes
