/**************************************************************************/
/* compile_sushiruntime.cpp                                               */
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
 * @file compile_sushiruntime.cpp
 * @brief Checks at compile time that the umbrella header alone names the runtime, the data handles, the graph builders, the vocabulary and the core types a consumer writes.
 * @author Mustafa Garip
 * @see tests/surface/api/README.md
 */

#include <SushiRuntime/sushiruntime.hpp>

#include <string>
#include <type_traits>

namespace
{
    static_assert(std::is_class_v<SushiRuntime::Runtime>);
    static_assert(std::is_class_v<SushiRuntime::Graph>);
    static_assert(std::is_class_v<SushiRuntime::DynamicGraph>);
    static_assert(std::is_class_v<SushiRuntime::Recorder>);
    static_assert(std::is_class_v<SushiRuntime::Buffer<float>>);
    static_assert(std::is_class_v<SushiRuntime::State<float>>);
    static_assert(std::is_class_v<SushiRuntime::Interop>);
    static_assert(std::is_class_v<SushiRuntime::AdvancedControls>);
    static_assert(std::is_class_v<SushiRuntime::Access>);
    static_assert(std::is_class_v<SushiRuntime::NodeOptions>);
    static_assert(std::is_class_v<SushiRuntime::RuntimeConfig>);
    static_assert(std::is_class_v<SushiRuntime::HostRuntimeConfig>);
    static_assert(std::is_class_v<SushiRuntime::PlanView>);
    static_assert(std::is_class_v<SushiRuntime::Extent<2>>);
    static_assert(std::is_class_v<SushiRuntime::Error>);
    static_assert(std::is_class_v<SushiRuntime::Result<int, SushiRuntime::Error>>);
    static_assert(std::is_class_v<SushiRuntime::Clock>);
    static_assert(std::is_class_v<SushiRuntime::SeededExecutor>);
    static_assert(std::is_class_v<SushiRuntime::ThreadPoolExecutor>);
    static_assert(std::is_enum_v<SushiRuntime::ErrorCode>);
    static_assert(std::is_enum_v<SushiRuntime::Residency>);
    static_assert(std::is_enum_v<SushiRuntime::Determinism>);
    static_assert(std::is_same_v<decltype(SushiRuntime::runtime_version_string()), const char*>);
    static_assert(std::is_same_v<decltype(SushiRuntime::sycl_toolchain()), std::string>);
} // namespace
