/**************************************************************************/
/* test_rebuild_variant.cpp                                               */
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
 * @file test_rebuild_variant.cpp
 * @brief Tests that each rebuild variant has its name in the result file.
 * @author Mustafa Garip
 */

#include <string>

#include <gtest/gtest.h>

#include "rebuild_variant.hpp"

using namespace GraphRuntimes;

/** @brief Tests that each rebuild variant is named as the variant column spells it. */
TEST(Small_RebuildVariant, EachVariantHasItsColumnName)
{
    EXPECT_EQ(std::string(rebuild_variant_name(RebuildVariant::Reuse)), "reuse");
    EXPECT_EQ(std::string(rebuild_variant_name(RebuildVariant::Update)), "update");
    EXPECT_EQ(std::string(rebuild_variant_name(RebuildVariant::Rebuild)), "rebuild");
    EXPECT_EQ(std::string(rebuild_variant_name(RebuildVariant::Record)), "record");
    EXPECT_EQ(std::string(rebuild_variant_name(RebuildVariant::Handed)), "handed");
}

/** @brief Tests that no iteration of an update adds what the one before it added. */
TEST(Small_RebuildVariant, AnUpdateAddsAnotherValueEveryIteration)
{
    EXPECT_NE(chain_increment(RebuildVariant::Update, 0),
              chain_increment(RebuildVariant::Update, 1));
    EXPECT_NE(chain_increment(RebuildVariant::Update, 1),
              chain_increment(RebuildVariant::Update, 2));
}

/** @brief Tests that no iteration of a handed chain adds what the one before it added. */
TEST(Small_RebuildVariant, AHandedChainAddsAnotherValueEveryIteration)
{
    EXPECT_NE(chain_increment(RebuildVariant::Handed, 0),
              chain_increment(RebuildVariant::Handed, 1));
    EXPECT_NE(chain_increment(RebuildVariant::Handed, 1),
              chain_increment(RebuildVariant::Handed, 2));
}

/** @brief Tests that a reuse adds one in every iteration, so its captures never change. */
TEST(Small_RebuildVariant, AReuseAddsTheSameValueEveryIteration)
{
    EXPECT_EQ(chain_increment(RebuildVariant::Reuse, 0), 1);
    EXPECT_EQ(chain_increment(RebuildVariant::Reuse, 1), 1);
}
