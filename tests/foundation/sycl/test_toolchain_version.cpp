/**************************************************************************/
/* test_toolchain_version.cpp                                             */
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
 * @file test_toolchain_version.cpp
 * @brief Tests that the toolchain that compiles the library is named.
 * @see tests/foundation/sycl/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/sycl/toolchain_version.hpp>

/** @brief Tests that the toolchain of this build states its version, which every supported one does. */
TEST(Small_ToolchainVersion, TheToolchainOfTheBuildIsNamed)
{
    const std::string version = SushiRuntime::Internal::SYCL::toolchain_version();

    EXPECT_NE(version, "unknown");
    EXPECT_NE(version.find_first_of("0123456789"), std::string::npos) << version;
}
