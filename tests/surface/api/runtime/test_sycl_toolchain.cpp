/**************************************************************************/
/* test_sycl_toolchain.cpp                                                */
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
 * @file test_sycl_toolchain.cpp
 * @brief Tests that the library names the SYCL implementation it was compiled with.
 * @see tests/surface/api/runtime/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/api/runtime/sycl_toolchain.hpp>
#include <SushiRuntime/sycl/toolchain_version.hpp>

/** @brief Tests that the library names the toolchain that compiled this test too. */
TEST(Small_SYCLToolchain, TheLibraryNamesTheToolchainOfItsBuild)
{
    using namespace SushiRuntime::Internal::SYCL;

    EXPECT_EQ(SushiRuntime::sycl_toolchain(), full_text(toolchain_version()));
}
