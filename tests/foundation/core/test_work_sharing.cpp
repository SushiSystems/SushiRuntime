/**************************************************************************/
/* test_work_sharing.cpp                                                  */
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
 * @file test_work_sharing.cpp
 * @brief Tests WorkSharing, the one sharing setting both tiers read.
 * @see tests/foundation/core/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <type_traits>

#include <gtest/gtest.h>

#include <SushiRuntime/core/work_sharing.hpp>

using namespace SushiRuntime;

namespace
{
    /** @brief Tests that WorkSharing is one byte, as SushiBLAS codes against it, and Off is its zero. */
    TEST(Small_WorkSharing, IsOneByteWithOffAsZero)
    {
        EXPECT_TRUE((std::is_same_v<std::underlying_type_t<WorkSharing>, std::uint8_t>));
        EXPECT_EQ(static_cast<std::uint8_t>(WorkSharing::Off), 0u);
    }
} // namespace
