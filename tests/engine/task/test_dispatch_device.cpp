/**************************************************************************/
/* test_dispatch_device.cpp                                               */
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
 * @file test_dispatch_device.cpp
 * @brief Tests DispatchDeviceScope, which names the device the command group being built runs on.
 * @see tests/engine/task/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/task/dispatch_device.hpp>

using SushiRuntime::Internal::Graph::DispatchDeviceScope;

/** @brief Tests that the device is named only while a scope is open, and an inner scope restores the outer one. */
TEST(Medium_DispatchDeviceScope, NamesTheDeviceOfTheInnermostOpenScope)
{
    const sycl::device outer;
    const sycl::device inner;
    EXPECT_EQ(DispatchDeviceScope::current(), nullptr) << "no scope is open yet";
    {
        const DispatchDeviceScope outer_scope(outer);
        EXPECT_EQ(DispatchDeviceScope::current(), &outer);
        {
            const DispatchDeviceScope inner_scope(inner);
            EXPECT_EQ(DispatchDeviceScope::current(), &inner);
        }
        EXPECT_EQ(DispatchDeviceScope::current(), &outer);
    }
    EXPECT_EQ(DispatchDeviceScope::current(), nullptr);
}
