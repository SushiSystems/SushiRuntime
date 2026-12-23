/**************************************************************************/
/* test_worker_device_profile.cpp                                         */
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
 * @file test_worker_device_profile.cpp
 * @brief Tests WorkerDeviceProfile::is_empty(): one stated field makes a profile count.
 * @see tests/extension/wire/README.md
 * @author Mustafa Garip
 */

#include <string>

#include <gtest/gtest.h>

#include <SushiRuntime/wire/worker_device_profile.hpp>

using namespace SushiRuntime::Distributed::Wire;

/** @brief Tests that a profile nobody filled states nothing. */
TEST(Small_WorkerDeviceProfile, AProfileNobodyFilledIsEmpty)
{
    EXPECT_TRUE(WorkerDeviceProfile{}.is_empty());
}

namespace
{
    /** @brief Holds a field of a profile and how a test states it. */
    struct FieldRow
    {
        const char* meaning;                     /**< Names the field in a test report. */
        void (*state)(WorkerDeviceProfile& out); /**< Gives the field a value. */
    };

    /** @brief Names a row by its field in a test report. */
    std::string name_of(const ::testing::TestParamInfo<FieldRow>& info)
    {
        return info.param.meaning;
    }

    const FieldRow K_FIELDS[] = {
        {"Capacity", [](WorkerDeviceProfile& out) { out.capacity_bytes = 1; }},
        {"Reserve", [](WorkerDeviceProfile& out) { out.reserve_bytes = 1; }},
        {"MemoryBandwidth", [](WorkerDeviceProfile& out) { out.memory_bandwidth = 1.0; }},
        {"BaseThroughput", [](WorkerDeviceProfile& out) { out.base_throughput = 1.0; }},
        {"Throughputs", [](WorkerDeviceProfile& out) { out.throughputs.resize(1); }},
        {"PowerOfZeroWatts", [](WorkerDeviceProfile& out) { out.power_watts = 0.0; }},
    };
} // namespace

/** @brief Runs a test once per field of a profile. */
class Small_WorkerDeviceProfileField : public ::testing::TestWithParam<FieldRow>
{
};

/** @brief Tests that a profile that states one field alone is not empty. */
TEST_P(Small_WorkerDeviceProfileField, AProfileThatStatesTheFieldIsNotEmpty)
{
    WorkerDeviceProfile profile;

    GetParam().state(profile);

    EXPECT_FALSE(profile.is_empty());
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_WorkerDeviceProfileField, ::testing::ValuesIn(K_FIELDS),
                         name_of);
