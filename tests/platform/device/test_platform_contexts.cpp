/**************************************************************************/
/* test_platform_contexts.cpp                                             */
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
 * @file test_platform_contexts.cpp
 * @brief Tests PlatformContexts: which devices share a SYCL context and which lists do not.
 * @see tests/platform/device/README.md
 * @author Mustafa Garip
 */

#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/device/platform_contexts.hpp>

#include "support/runtime_environment.hpp"

using SushiRuntime::Internal::Device::PlatformContexts;

/** @brief Fixture of the context tests, which make contexts on the device of the program's queue. */
class Medium_PlatformContexts : public TestSupport::RuntimeTest
{
};

/** @brief Tests that two devices of one platform are given one context. */
TEST_F(Medium_PlatformContexts, TwoDevicesOfOnePlatformShareAContext)
{
    const sycl::device device = queue().get_device();
    PlatformContexts contexts({device, device});

    EXPECT_TRUE(contexts.context_of(0) == contexts.context_of(1));
}

/** @brief Tests that two lists of the same device hold two contexts. */
TEST_F(Medium_PlatformContexts, TwoListsOfOneDeviceShareNoContext)
{
    const sycl::device device = queue().get_device();
    PlatformContexts first({device});
    PlatformContexts second({device});

    EXPECT_FALSE(first.context_of(0) == second.context_of(0));
}
