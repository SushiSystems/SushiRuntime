/**************************************************************************/
/* test_device_index.cpp                                                    */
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
 * @file test_device_index.cpp
 * @brief Tests that DeviceIndex wraps an integer and refuses a bare one.
 * @see tests/surface/api/data/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include <type_traits>

#include <SushiRuntime/api/data/device_index.hpp>

using SushiRuntime::DeviceIndex;

namespace
{
    TEST(Small_DeviceIndex, HoldsTheIntegerItWasGiven)
    {
        EXPECT_EQ(DeviceIndex(3).value(), 3u);
        EXPECT_EQ(DeviceIndex().value(), 0u);
        EXPECT_EQ(DeviceIndex(2), DeviceIndex(2));
        EXPECT_NE(DeviceIndex(2), DeviceIndex(3));
    }

    TEST(Small_DeviceIndex, ABareIntegerDoesNotConvertToIt)
    {
        EXPECT_FALSE((std::is_convertible_v<int, DeviceIndex>));
        EXPECT_TRUE((std::is_constructible_v<DeviceIndex, std::size_t>));
    }
} // namespace
