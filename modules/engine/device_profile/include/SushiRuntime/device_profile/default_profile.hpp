/**************************************************************************/
/* default_profile.hpp                                                    */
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
 * @file default_profile.hpp
 * @brief Declares default_profile(), the static profile of a device that states none, by its kind.
 * @see modules/engine/device_profile/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/device_profile/device_profile.hpp>
#include <SushiRuntime/machine/device_kind.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /**
         * @brief Returns the static profile of a device of @p kind with @p memory_bytes of memory that stated none.
         *
         * The pool holds @p memory_bytes and reserves nothing; the rates are the module README's table for the
         * kind; no throughput per kind, no copy path, no host link and no power are stated.
         */
        [[nodiscard]] SUSHIRUNTIME_API DeviceProfile default_profile(DeviceKind kind, std::uint64_t memory_bytes);
    } // namespace Internal::Coherence
} // namespace SushiRuntime
