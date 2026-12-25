/**************************************************************************/
/* test_backend_name.cpp                                                  */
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
 * @file test_backend_name.cpp
 * @brief Tests the text name of every backend and which one runs on the host.
 * @see tests/foundation/sycl/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/sycl/backend_name.hpp>

using namespace SushiRuntime::Internal::SYCL;

/** @brief Tests that each known backend has the name the log and the profile state. */
TEST(Small_BackendName, AKnownBackendHasItsName)
{
    EXPECT_STREQ(backend_name(K_OPENCL_BACKEND), "opencl");
    EXPECT_STREQ(backend_name(K_LEVEL_ZERO_BACKEND), "level_zero");
    EXPECT_STREQ(backend_name(K_CUDA_BACKEND), "cuda");
    EXPECT_STREQ(backend_name(K_HIP_BACKEND), "hip");
}

/** @brief Tests that a backend the library does not know is named other. */
TEST(Small_BackendName, AnUnknownBackendIsOther)
{
    EXPECT_STREQ(backend_name(static_cast<sycl::backend>(0x7F)), "other");
}

/** @brief Tests that no backend of a driver counts as the CPU backend a toolchain runs itself. */
TEST(Small_BackendName, ABackendOfADriverIsNotTheHostBackend)
{
    EXPECT_FALSE(is_host_backend(K_OPENCL_BACKEND));
    EXPECT_FALSE(is_host_backend(K_LEVEL_ZERO_BACKEND));
    EXPECT_FALSE(is_host_backend(K_CUDA_BACKEND));
    EXPECT_FALSE(is_host_backend(K_HIP_BACKEND));
}
