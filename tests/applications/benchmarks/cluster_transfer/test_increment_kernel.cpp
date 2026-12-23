/**************************************************************************/
/* test_increment_kernel.cpp                                              */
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
 * @file test_increment_kernel.cpp
 * @brief Tests what the kernel of the cluster_transfer benchmark writes.
 * @see tests/applications/benchmarks/cluster_transfer/README.md
 * @author Mustafa Garip
 */

#include <gtest/gtest.h>

#include "increment_kernel.hpp"

TEST(Small_ClusterTransferKernel, AnElementOfTheOutputIsTheInputsPlusOne)
{
    const float input[] = {4.0f, 1.5f, -3.0f};
    float output[] = {0.0f, 0.0f, 0.0f};

    ClusterTransfer::increment_element(input, output, 1);

    EXPECT_EQ(output[0], 0.0f);
    EXPECT_EQ(output[1], 2.5f);
    EXPECT_EQ(output[2], 0.0f);
}
