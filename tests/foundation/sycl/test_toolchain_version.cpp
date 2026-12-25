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
 * @brief Tests that the toolchain of the build is named, and the two texts a toolchain is given.
 * @see tests/foundation/sycl/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <SushiRuntime/sycl/toolchain_version.hpp>

using namespace SushiRuntime::Internal::SYCL;

/** @brief Tests that the toolchain of this build states its version, which every supported one does. */
TEST(Small_ToolchainVersion, TheToolchainOfTheBuildIsNamed)
{
    const ToolchainVersion toolchain = toolchain_version();

    EXPECT_NE(toolchain.name, "unknown");
    EXPECT_NE(toolchain.version, "");
}

/** @brief Tests that the full text holds the name, the version and the date of the compiler. */
TEST(Small_ToolchainVersion, TheFullTextHoldsAllThatIsStated)
{
    EXPECT_EQ(full_text({"DPC++ libsycl", "8.0.0", "20251229"}),
              "DPC++ libsycl 8.0.0 compiler 20251229");
    EXPECT_EQ(full_text({"SushiSYCL", "0.1.0", ""}), "SushiSYCL 0.1.0");
    EXPECT_EQ(full_text({"unknown", "", ""}), "unknown");
}

/** @brief Tests that a profile records the date of a compiler, and the full text without one. */
TEST(Small_ToolchainVersion, TheRecordedTextIsTheDateWhereThereIsOne)
{
    EXPECT_EQ(recorded_text({"DPC++ libsycl", "8.0.0", "20251229"}), "20251229");
    EXPECT_EQ(recorded_text({"SushiSYCL", "0.1.0", ""}), "SushiSYCL 0.1.0");
}
