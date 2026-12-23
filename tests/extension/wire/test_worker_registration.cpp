/**************************************************************************/
/* test_worker_registration.cpp                                           */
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
 * @file test_worker_registration.cpp
 * @brief Tests WorkerRegistration: the REGISTER bytes, the payloads it refuses and its texts.
 * @see tests/extension/wire/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <initializer_list>
#include <optional>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/node_label.hpp>
#include <SushiRuntime/machine/operating_system.hpp>

#include <SushiRuntime/wire/wire_codec.hpp>
#include <SushiRuntime/wire/worker_device_profile.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Distributed::Wire;

namespace
{
    /** @brief Names a run of wire bytes. */
    using Bytes = std::vector<std::byte>;

    /** @brief Builds a byte vector from literal values. */
    Bytes bytes_of(std::initializer_list<unsigned> values)
    {
        Bytes bytes;
        bytes.reserve(values.size());
        for (const unsigned value : values)
            bytes.push_back(static_cast<std::byte>(value));
        return bytes;
    }

    /** @brief Returns the key of the example's GPU: CUDA, a UUID of bytes A0..AF, ordinal 3. */
    DeviceKey example_key()
    {
        DeviceKey key;
        key.backend = DeviceBackend::CUDA;
        key.id_kind = HardwareIDKind::UUID;
        for (std::size_t index = 0; index < key.hardware_id.size(); ++index)
            key.hardware_id[index] = static_cast<std::uint8_t>(0xA0 + index);
        key.ordinal = 3;
        return key;
    }

    /** @brief Returns a profile that states every field once. */
    WorkerDeviceProfile example_profile()
    {
        WorkerDeviceProfile profile;
        profile.capacity_bytes = 0x100;
        profile.reserve_bytes = 0x10;
        profile.memory_bandwidth = 2.0;
        profile.base_throughput = 1.0;
        profile.throughputs = {WorkerThroughput{0x11223344u, 0.5}};
        profile.power_watts = 4.0;
        return profile;
    }

    /** @brief Returns the registration of a Linux box with a profiled GPU and one label. */
    WorkerRegistration example()
    {
        WorkerRegistration registration;
        registration.build_id = "b1";
        registration.facts.name = "node";
        registration.facts.operating_system = OperatingSystem::Linux;
        registration.facts.devices = {
            DeviceFacts{DeviceKind::GPU, "gpu0", 0x0000000200000000ull, example_key()}};
        registration.facts.labels = {NodeLabel{"rack", "r4"}};
        registration.profiles = {example_profile()};
        registration.operations = {OperationID(0x11223344u), OperationID(0xAABBCCDDu)};
        registration.max_jobs = 1024;
        registration.cache_budget = 0x0000000100000000ull;
        return registration;
    }

    /** @brief Returns the REGISTER payload of the example, field by field. */
    Bytes golden_register()
    {
        return bytes_of({
            0x02, 0x00, 0x62, 0x31,
            0x04, 0x00, 0x6E, 0x6F, 0x64, 0x65,
            0x01,
            0x01, 0x00, 0x00, 0x00,
            0x01, 0x04, 0x00, 0x67, 0x70, 0x75, 0x30,
            0x00, 0x00, 0x00, 0x00, 0x02, 0x00, 0x00, 0x00,
            0x02, 0x01,
            0xA0, 0xA1, 0xA2, 0xA3, 0xA4, 0xA5, 0xA6, 0xA7,
            0xA8, 0xA9, 0xAA, 0xAB, 0xAC, 0xAD, 0xAE, 0xAF,
            0x03, 0x00, 0x00, 0x00,
            0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xF0, 0x3F,
            0x01, 0x00, 0x00, 0x00,
            0x44, 0x33, 0x22, 0x11, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xE0, 0x3F,
            0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x10, 0x40,
            0x01, 0x00, 0x00, 0x00,
            0x04, 0x00, 0x72, 0x61, 0x63, 0x6B,
            0x02, 0x00, 0x72, 0x34,
            0x02, 0x00, 0x00, 0x00,
            0x44, 0x33, 0x22, 0x11,
            0xDD, 0xCC, 0xBB, 0xAA,
            0x00, 0x04, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
        });
    }

    /** @brief Decodes a payload into @p out and returns the outcome. */
    DecodeResult decode(const Bytes& payload, WorkerRegistration& out)
    {
        return WorkerRegistration::decode({payload.data(), payload.size()}, out);
    }
} // namespace

/** @brief Tests that the example encodes to the bytes written down here. */
TEST(Small_WorkerRegistration, GoldenBytes_Register)
{
    Bytes payload;

    ASSERT_EQ(example().encode(payload), CodecStatus::Ok);

    EXPECT_EQ(payload, golden_register());
}

/** @brief Tests that the bytes written down here decode to every field of the example. */
TEST(Small_WorkerRegistration, DecodeReadsEveryFieldOfTheGoldenBytes)
{
    WorkerRegistration decoded;

    ASSERT_TRUE(decode(golden_register(), decoded).ok());

    EXPECT_EQ(decoded.build_id, "b1");
    EXPECT_EQ(decoded.facts.name, "node");
    EXPECT_EQ(decoded.facts.operating_system, OperatingSystem::Linux);
    ASSERT_EQ(decoded.facts.devices.size(), 1u);
    EXPECT_EQ(decoded.facts.devices[0].kind, DeviceKind::GPU);
    EXPECT_EQ(decoded.facts.devices[0].name, "gpu0");
    EXPECT_EQ(decoded.facts.devices[0].memory_bytes, 0x0000000200000000ull);
    EXPECT_EQ(decoded.facts.devices[0].key, example_key());
    ASSERT_EQ(decoded.profiles.size(), 1u);
    EXPECT_EQ(decoded.profiles[0].capacity_bytes, 0x100u);
    EXPECT_EQ(decoded.profiles[0].reserve_bytes, 0x10u);
    EXPECT_EQ(decoded.profiles[0].memory_bandwidth, 2.0);
    EXPECT_EQ(decoded.profiles[0].base_throughput, 1.0);
    EXPECT_EQ(decoded.profiles[0].throughputs, example_profile().throughputs);
    EXPECT_EQ(decoded.profiles[0].power_watts, std::optional<double>(4.0));
    ASSERT_EQ(decoded.facts.labels.size(), 1u);
    EXPECT_EQ(decoded.facts.labels[0].key, "rack");
    EXPECT_EQ(decoded.facts.labels[0].value, "r4");
    EXPECT_EQ(decoded.operations, example().operations);
    EXPECT_EQ(decoded.max_jobs, 1024u);
    EXPECT_EQ(decoded.cache_budget, 0x0000000100000000ull);
}

/** @brief Tests that several devices and labels keep their order, empty texts included. */
TEST(Small_WorkerRegistration, DevicesAndLabelsKeepTheirOrder)
{
    WorkerRegistration sent;
    sent.facts.operating_system = OperatingSystem::Windows;
    sent.facts.devices = {DeviceFacts{DeviceKind::CPU, "cpu0", 0x100000000ull, DeviceKey{}},
                          DeviceFacts{DeviceKind::Accelerator, "", 0, DeviceKey{}}};
    sent.facts.labels = {NodeLabel{"role", "trainer"}, NodeLabel{"gpu", ""}};
    Bytes payload;
    ASSERT_EQ(sent.encode(payload), CodecStatus::Ok);
    WorkerRegistration received;

    ASSERT_TRUE(decode(payload, received).ok());

    EXPECT_EQ(received.facts.operating_system, OperatingSystem::Windows);
    ASSERT_EQ(received.facts.devices.size(), 2u);
    EXPECT_EQ(received.facts.devices[0].name, "cpu0");
    EXPECT_EQ(received.facts.devices[1].kind, DeviceKind::Accelerator);
    EXPECT_TRUE(received.facts.devices[1].name.empty());
    ASSERT_EQ(received.facts.labels.size(), 2u);
    EXPECT_EQ(received.facts.labels[0].key, "role");
    EXPECT_EQ(received.facts.labels[1].key, "gpu");
    EXPECT_TRUE(received.facts.labels[1].value.empty());
}

/** @brief Tests that every text outlives the frame it was read from. */
TEST(Small_WorkerRegistration, TheFactsOutliveTheirFrame)
{
    Bytes payload = golden_register();
    WorkerRegistration registration;
    ASSERT_TRUE(decode(payload, registration).ok());

    payload.assign(payload.size(), std::byte{0x23});

    EXPECT_EQ(registration.build_id, "b1");
    EXPECT_EQ(registration.facts.name, "node");
    EXPECT_EQ(registration.facts.devices[0].name, "gpu0");
    EXPECT_EQ(registration.facts.labels[0].key, "rack");
    EXPECT_EQ(registration.facts.labels[0].value, "r4");
}

/** @brief Tests that a device past the end of the profiles arrives with an empty one. */
TEST(Small_WorkerRegistration, ADevicePastTheProfilesArrivesWithAnEmptyOne)
{
    WorkerRegistration sent;
    sent.facts.devices.resize(2);
    sent.profiles.resize(1);
    sent.profiles[0].capacity_bytes = 7;
    Bytes payload;
    ASSERT_EQ(sent.encode(payload), CodecStatus::Ok);
    WorkerRegistration received;

    ASSERT_TRUE(decode(payload, received).ok());

    ASSERT_EQ(received.profiles.size(), 2u);
    EXPECT_EQ(received.profiles[0].capacity_bytes, 7u);
    EXPECT_TRUE(received.profiles[1].is_empty());
}

/** @brief Runs a test once per strict prefix of the golden payload. */
class Small_WorkerRegistrationPrefix : public ::testing::TestWithParam<std::size_t>
{
};

/** @brief Tests that a payload cut short is refused at an offset inside it. */
TEST_P(Small_WorkerRegistrationPrefix, APayloadCutShortIsRefused)
{
    const Bytes golden = golden_register();
    const Bytes prefix(golden.begin(), golden.begin() + static_cast<std::ptrdiff_t>(GetParam()));
    WorkerRegistration registration;

    const DecodeResult result = decode(prefix, registration);

    EXPECT_FALSE(result.ok());
    EXPECT_LE(result.offset, prefix.size());
}

INSTANTIATE_TEST_SUITE_P(Lengths, Small_WorkerRegistrationPrefix,
                         ::testing::Range<std::size_t>(0, golden_register().size()));

/** @brief Tests that a byte behind the last field is refused. */
TEST(Small_WorkerRegistration, ATrailingByteIsRefused)
{
    Bytes payload = golden_register();
    payload.push_back(std::byte{0x00});
    WorkerRegistration registration;

    EXPECT_EQ(decode(payload, registration).status, CodecStatus::TrailingBytes);
}

namespace
{
    /** @brief Holds a byte of the golden payload and a value its field does not have. */
    struct ByteRow
    {
        const char* meaning; /**< Names the field in a test report. */
        std::size_t offset;  /**< The offset of the byte. */
        unsigned value;      /**< The value outside the field's range. */
    };

    /** @brief Names a row by its field in a test report. */
    std::string name_of_byte(const ::testing::TestParamInfo<ByteRow>& info)
    {
        return info.param.meaning;
    }

    /** @brief Holds the offset of the operating system: behind "b1" and "node". */
    constexpr std::size_t K_SYSTEM_OFFSET = 4 + 6;

    /** @brief Holds the offset of the device count. */
    constexpr std::size_t K_DEVICES_OFFSET = K_SYSTEM_OFFSET + 1;

    /** @brief Holds the offset of the device kind. */
    constexpr std::size_t K_KIND_OFFSET = K_DEVICES_OFFSET + 4;

    /** @brief Holds the offset of the backend: behind the kind, "gpu0" and the memory. */
    constexpr std::size_t K_BACKEND_OFFSET = K_KIND_OFFSET + 1 + 6 + 8;

    /** @brief Holds the offset of the byte that says whether the power is stated. */
    constexpr std::size_t K_POWER_OFFSET = K_BACKEND_OFFSET + 22 + 32 + 4 + 12;

    const ByteRow K_BYTES_OUT_OF_RANGE[] = {
        {"OperatingSystem", K_SYSTEM_OFFSET, 3},
        {"DeviceKind", K_KIND_OFFSET, 4},
        {"DeviceBackend", K_BACKEND_OFFSET, 0xFF},
        {"HardwareIDKind", K_BACKEND_OFFSET + 1, 0xFF},
        {"PowerFlag", K_POWER_OFFSET, 2},
    };
} // namespace

/** @brief Runs a test once per field that has a closed range. */
class Small_WorkerRegistrationRange : public ::testing::TestWithParam<ByteRow>
{
};

/** @brief Tests that a value outside a field's range is refused at its offset. */
TEST_P(Small_WorkerRegistrationRange, AValueOutsideTheRangeIsRefusedAtItsOffset)
{
    const ByteRow& row = GetParam();
    Bytes payload = golden_register();
    payload[row.offset] = static_cast<std::byte>(row.value);
    WorkerRegistration registration;

    const DecodeResult result = decode(payload, registration);

    EXPECT_EQ(result.status, CodecStatus::OutOfRange);
    EXPECT_EQ(result.offset, row.offset);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_WorkerRegistrationRange,
                         ::testing::ValuesIn(K_BYTES_OUT_OF_RANGE), name_of_byte);

namespace
{
    /** @brief Holds the bytes from the device count on, with a count they cannot hold. */
    struct CountRow
    {
        const char* meaning; /**< Names the case in a test report. */
        Bytes counts;        /**< The counts up to the one that is refused. */
        std::size_t zeros;   /**< The zero bytes behind it. */
    };

    /** @brief Names a row by its meaning in a test report. */
    std::string name_of_count(const ::testing::TestParamInfo<CountRow>& info)
    {
        return info.param.meaning;
    }

    const CountRow K_COUNTS[] = {
        {"DevicesAboveEverything", bytes_of({0xFF, 0xFF, 0xFF, 0xFF}), 70},
        // A device takes at least 70 bytes, so 139 bytes hold one and not two.
        {"OneDeviceTooMany", bytes_of({0x02, 0x00, 0x00, 0x00}), 139},
        // 0x40000000 labels of four bytes come to 2^32 bytes, past a 32-bit product.
        {"LabelsPastA32BitProduct",
         bytes_of({0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x40}), 8},
        {"OperationsAboveEverything",
         bytes_of({0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0xFF, 0xFF, 0xFF, 0xFF}), 12},
        // Twelve bytes hold three operations and not four.
        {"OneOperationTooMany",
         bytes_of({0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x00, 0x00, 0x00}), 12},
    };
} // namespace

/** @brief Runs a test once per count the payload cannot hold. */
class Small_WorkerRegistrationCount : public ::testing::TestWithParam<CountRow>
{
};

/** @brief Tests that a count the payload cannot hold is refused before anything is reserved. */
TEST_P(Small_WorkerRegistrationCount, ACountThePayloadCannotHoldReservesNothing)
{
    const CountRow& row = GetParam();
    const Bytes golden = golden_register();
    Bytes payload(golden.begin(), golden.begin() + K_DEVICES_OFFSET);
    payload.insert(payload.end(), row.counts.begin(), row.counts.end());
    payload.resize(payload.size() + row.zeros);
    WorkerRegistration registration;

    const DecodeResult result = decode(payload, registration);

    EXPECT_EQ(result.status, CodecStatus::OutOfRange);
    EXPECT_EQ(result.offset, K_DEVICES_OFFSET + row.counts.size() - 4);
    EXPECT_EQ(registration.facts.devices.capacity(), 0u);
    EXPECT_EQ(registration.facts.labels.capacity(), 0u);
    EXPECT_EQ(registration.operations.capacity(), 0u);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_WorkerRegistrationCount, ::testing::ValuesIn(K_COUNTS),
                         name_of_count);

namespace
{
    /** @brief Pairs a text of a registration with the words that name it in a refusal. */
    struct TextRow
    {
        const char* meaning;                                 /**< Names the row in a report. */
        const char* field;                                   /**< The words of the refusal. */
        std::string& (*text_of)(WorkerRegistration& source); /**< Finds the text. */
    };

    /** @brief Names a row by its meaning in a test report. */
    std::string name_of_text(const ::testing::TestParamInfo<TextRow>& info)
    {
        return info.param.meaning;
    }

    const TextRow K_TEXTS[] = {
        {"WorkerName", "the worker name",
         [](WorkerRegistration& source) -> std::string& { return source.facts.name; }},
        {"BuildID", "the build id",
         [](WorkerRegistration& source) -> std::string& { return source.build_id; }},
        {"DeviceName", "the name of device 0",
         [](WorkerRegistration& source) -> std::string& { return source.facts.devices[0].name; }},
        {"LabelKey", "the key of label",
         [](WorkerRegistration& source) -> std::string& { return source.facts.labels[0].key; }},
        {"LabelValue", "the value of label 'rack'",
         [](WorkerRegistration& source) -> std::string& { return source.facts.labels[0].value; }},
    };
} // namespace

/** @brief Runs a test once per text of a registration. */
class Small_WorkerRegistrationText : public ::testing::TestWithParam<TextRow>
{
};

/** @brief Tests that a text of 255 bytes is sendable and encodes. */
TEST_P(Small_WorkerRegistrationText, ATextOf255BytesIsSendable)
{
    WorkerRegistration registration = example();
    GetParam().text_of(registration) = std::string(255, 'n');
    Bytes payload;

    EXPECT_FALSE(unsendable_fact(registration).has_value());
    EXPECT_EQ(registration.encode(payload), CodecStatus::Ok);
}

/** @brief Tests that a text of 256 bytes does not encode and is named with its field. */
TEST_P(Small_WorkerRegistrationText, ATextOf256BytesIsNamedWithItsField)
{
    WorkerRegistration registration = example();
    GetParam().text_of(registration) = std::string(256, 'n');
    Bytes payload;

    const std::optional<std::string> problem = unsendable_fact(registration);

    EXPECT_EQ(registration.encode(payload), CodecStatus::TooLong);
    ASSERT_TRUE(problem.has_value());
    EXPECT_EQ(problem->rfind(GetParam().field, 0), 0u) << *problem;
    EXPECT_NE(problem->find("256 bytes"), std::string::npos) << *problem;
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_WorkerRegistrationText, ::testing::ValuesIn(K_TEXTS),
                         name_of_text);
