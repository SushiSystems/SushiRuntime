/**************************************************************************/
/* operand_map.hpp                                                        */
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
 * @file operand_map.hpp
 * @brief Declares OperandMap, the range map of one operand of a split node, named by its position.
 * @author Mustafa Garip
 * @see modules/foundation/machine/README.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/machine/range_map.hpp>

namespace SushiRuntime
{
    /**
     * @brief Names an operand by its position among the node's bound operands, the order a kernel
     *        receives them in, and the bytes of it each part touches.
     * @see modules/foundation/machine/README.md
     */
    struct OperandMap
    {
        std::uint32_t operand = 0; /**< Position of the operand among the node's bound operands. */
        RangeMap map;              /**< The bytes of the operand each part touches. */

        /** @brief Returns whether every field is equal. */
        [[nodiscard]] bool operator==(const OperandMap& other) const noexcept
        {
            return operand == other.operand && map == other.map;
        }

        /** @brief Returns whether a field differs. */
        [[nodiscard]] bool operator!=(const OperandMap& other) const noexcept
        {
            return !(*this == other);
        }
    };
} // namespace SushiRuntime
