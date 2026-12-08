/**************************************************************************/
/* compile_sushiruntime_testing.cpp                                       */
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
 * @file compile_sushiruntime_testing.cpp
 * @brief Checks at compile time that the testing umbrella header alone names the stand-ins a consumer writes in its tests.
 * @author Mustafa Garip
 * @see tests/surface/api/README.md
 */

#include <SushiRuntime/sushiruntime_testing.hpp>

#include <type_traits>

namespace
{
    static_assert(std::is_class_v<SushiRuntime::Detail::RecordingAllocationOwner>);
} // namespace
