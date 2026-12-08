/**************************************************************************/
/* work_sharing.hpp                                                       */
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
 * @file work_sharing.hpp
 * @brief Declares WorkSharing, the switch that lets a runtime share a node's work among its devices.
 * @see modules/foundation/core/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

namespace SushiRuntime
{
    /** @brief Names whether a runtime shares work among its devices, and what the sharing makes smaller. */
    enum class WorkSharing : std::uint8_t
    {
        Off,   /**< Every node runs whole; nothing is partitioned live. */
        Time,  /**< Nodes are placed and split so the modelled step is shortest. */
        Energy /**< Nodes are split only when the sum of power times busy time falls. */
    };
} // namespace SushiRuntime
