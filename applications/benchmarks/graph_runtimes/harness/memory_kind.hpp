/**************************************************************************/
/* memory_kind.hpp                                                        */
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
 * @file memory_kind.hpp
 * @brief Declares MemoryKind, where a row's arrays live.
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

namespace GraphRuntimes
{
    /** @brief Says where a row's arrays live. */
    enum class MemoryKind : std::uint8_t
    {
        Device, /**< Device memory: cudaMalloc, or Residency::Device. */
        Shared  /**< Migrating memory: cudaMallocManaged, or Residency::Shared. */
    };

    /** @brief Returns the name a memory kind has on the command line and in the CSV. */
    [[nodiscard]] inline const char* memory_kind_name(MemoryKind memory) noexcept
    {
        return memory == MemoryKind::Device ? "device" : "shared";
    }
} // namespace GraphRuntimes
