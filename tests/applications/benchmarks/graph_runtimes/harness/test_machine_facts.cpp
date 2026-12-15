/**************************************************************************/
/* test_machine_facts.cpp                                                 */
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
 * @file test_machine_facts.cpp
 * @brief Tests the machine facts a result file starts with.
 * @author Mustafa Garip
 */

#include <string>

#include <gtest/gtest.h>

#include "machine_facts.hpp"

using namespace GraphRuntimes;

/** @brief Tests that the facts name an operating system and a positive count of threads. */
TEST(Medium_MachineFacts, TheFactsNameTheSystemAndItsThreads)
{
    const MachineFacts facts = read_machine_facts();

    EXPECT_FALSE(facts.operating_system.empty());
    EXPECT_GT(std::stoul(facts.logical_processors), 0ul);
}

/** @brief Tests that the processor's name carries no trailing space. */
TEST(Medium_MachineFacts, TheProcessorNameEndsWithoutASpace)
{
    const std::string processor = read_machine_facts().processor;

    ASSERT_FALSE(processor.empty());
    EXPECT_NE(processor.back(), ' ');
}

/** @brief Tests that the facts name a driver model, or say that none can be named. */
TEST(Medium_MachineFacts, TheFactsNameADriverModel)
{
    const std::string model = read_machine_facts().driver_model;

    ASSERT_FALSE(model.empty());
    EXPECT_NE(model.back(), ' ');
}
