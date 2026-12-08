/**************************************************************************/
/* test_objective_for.cpp                                                 */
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
 * @file test_objective_for.cpp
 * @brief Tests objective_for(), the objective each WorkSharing setting names.
 * @see tests/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <memory>

#include <gtest/gtest.h>

#include <SushiRuntime/partitioning/energy_objective.hpp>
#include <SushiRuntime/partitioning/objective_for.hpp>
#include <SushiRuntime/partitioning/time_objective.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Coherence;

namespace
{
    /** @brief Tests that Off names no objective, Time a TimeObjective and Energy an EnergyObjective. */
    TEST(Small_ObjectiveFor, NamesTheObjectiveOfEachSetting)
    {
        EXPECT_EQ(objective_for(WorkSharing::Off), nullptr);
        EXPECT_NE(std::dynamic_pointer_cast<const TimeObjective>(objective_for(WorkSharing::Time)), nullptr);
        EXPECT_NE(std::dynamic_pointer_cast<const EnergyObjective>(objective_for(WorkSharing::Energy)), nullptr);
    }
} // namespace
