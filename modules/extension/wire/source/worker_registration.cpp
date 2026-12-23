/**************************************************************************/
/* worker_registration.cpp                                                */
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
 * @file worker_registration.cpp
 * @brief Encodes and decodes REGISTER and checks the texts it carries.
 * @author Mustafa Garip
 * @see modules/extension/wire/README.md
 */

#include <SushiRuntime/wire/worker_registration.hpp>

#include <utility>

#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/machine/device_facts.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/node_label.hpp>
#include <SushiRuntime/machine/operating_system.hpp>

namespace SushiRuntime::Distributed::Wire
{
    namespace
    {
        /** @brief Counts the bytes of a label's key an error text repeats. */
        constexpr std::size_t K_QUOTED_KEY_BYTES = 32;

        /** @brief Holds the encoded size of one operation identifier. */
        constexpr std::size_t K_OPERATION_BYTES = 4;

        /** @brief Holds the encoded size of a device key: backend, id kind, id bytes, ordinal. */
        constexpr std::size_t K_DEVICE_KEY_BYTES = 22;

        /** @brief Holds the smallest encoded size of a profile: four numbers, no rate, no power. */
        constexpr std::size_t K_DEVICE_PROFILE_MIN_BYTES = 37;

        /** @brief Holds the smallest encoded size of a device, whose name is then empty. */
        constexpr std::size_t K_DEVICE_MIN_BYTES =
            11 + K_DEVICE_KEY_BYTES + K_DEVICE_PROFILE_MIN_BYTES;

        /** @brief Holds the encoded size of one throughput: kind, rate. */
        constexpr std::size_t K_THROUGHPUT_BYTES = 12;

        /** @brief Holds the smallest encoded size of one label: two empty strings. */
        constexpr std::size_t K_LABEL_MIN_BYTES = 4;

        /** @brief Appends a device key: backend, id kind, the sixteen id bytes, ordinal. */
        void put_device_key(FieldWriter& writer, const DeviceKey& key)
        {
            writer.put_enum(key.backend);
            writer.put_enum(key.id_kind);
            for (const std::uint8_t byte : key.hardware_id)
                writer.put_u8(byte);
            writer.put_u32(key.ordinal);
        }

        /** @brief Reads a device key written by put_device_key(). */
        DeviceKey read_device_key(FieldReader& reader) noexcept
        {
            DeviceKey key;
            key.backend = reader.read_enum(DeviceBackend::Host, DeviceBackend::OpenCL);
            key.id_kind = reader.read_enum(HardwareIDKind::None, HardwareIDKind::PCIAddress);
            for (std::uint8_t& byte : key.hardware_id)
                byte = reader.read_u8();
            key.ordinal = reader.read_u32();
            return key;
        }

        /** @brief Appends a profile: the four numbers, the rates behind their count, the power. */
        void put_device_profile(FieldWriter& writer, const WorkerDeviceProfile& profile)
        {
            writer.put_u64(profile.capacity_bytes);
            writer.put_u64(profile.reserve_bytes);
            writer.put_f64(profile.memory_bandwidth);
            writer.put_f64(profile.base_throughput);
            writer.put_count(profile.throughputs.size());
            for (const WorkerThroughput& throughput : profile.throughputs)
            {
                writer.put_u32(throughput.kind);
                writer.put_f64(throughput.operations_per_second);
            }
            writer.put_bool(profile.power_watts.has_value());
            if (profile.power_watts)
                writer.put_f64(*profile.power_watts);
        }

        /** @brief Reads a profile; a number not finite or below zero fails with OutOfRange. */
        WorkerDeviceProfile read_device_profile(FieldReader& reader)
        {
            WorkerDeviceProfile profile;
            profile.capacity_bytes = reader.read_u64();
            profile.reserve_bytes = reader.read_u64();
            profile.memory_bandwidth = reader.read_f64_at_least_zero();
            profile.base_throughput = reader.read_f64_at_least_zero();
            const std::uint32_t count = reader.read_count(K_THROUGHPUT_BYTES);
            profile.throughputs.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                WorkerThroughput throughput;
                throughput.kind = reader.read_u32();
                throughput.operations_per_second = reader.read_f64_at_least_zero();
                profile.throughputs.push_back(throughput);
            }
            if (reader.read_bool())
                profile.power_watts = reader.read_f64_at_least_zero();
            return profile;
        }

        /** @brief Appends the devices behind their count, each with its profile. */
        void put_devices(FieldWriter& writer, const std::vector<DeviceFacts>& devices,
                         const std::vector<WorkerDeviceProfile>& profiles)
        {
            const WorkerDeviceProfile no_profile;
            writer.put_count(devices.size());
            for (std::size_t index = 0; index < devices.size(); ++index)
            {
                const DeviceFacts& device = devices[index];
                writer.put_enum(device.kind);
                writer.put_string(device.name);
                writer.put_u64(device.memory_bytes);
                put_device_key(writer, device.key);
                put_device_profile(writer,
                                   index < profiles.size() ? profiles[index] : no_profile);
            }
        }

        /** @brief Reads the devices; reserves once, after the count passed its check. */
        void read_devices(FieldReader& reader, std::vector<DeviceFacts>& devices,
                          std::vector<WorkerDeviceProfile>& profiles)
        {
            const std::uint32_t count = reader.read_count(K_DEVICE_MIN_BYTES);
            devices.clear();
            profiles.clear();
            devices.reserve(count);
            profiles.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                DeviceFacts device;
                device.kind = reader.read_enum(DeviceKind::CPU, DeviceKind::Other);
                device.name = std::string(reader.read_string());
                device.memory_bytes = reader.read_u64();
                device.key = read_device_key(reader);
                devices.push_back(std::move(device));
                profiles.push_back(read_device_profile(reader));
            }
        }

        /** @brief Appends the labels behind their count. */
        void put_labels(FieldWriter& writer, const std::vector<NodeLabel>& labels)
        {
            writer.put_count(labels.size());
            for (const NodeLabel& label : labels)
            {
                writer.put_string(label.key);
                writer.put_string(label.value);
            }
        }

        /** @brief Reads the labels; reserves once, after the count passed its check. */
        void read_labels(FieldReader& reader, std::vector<NodeLabel>& labels)
        {
            const std::uint32_t count = reader.read_count(K_LABEL_MIN_BYTES);
            labels.clear();
            labels.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                NodeLabel label;
                label.key = std::string(reader.read_string());
                label.value = std::string(reader.read_string());
                labels.push_back(std::move(label));
            }
        }

        /** @brief Appends the operations behind their count. */
        void put_operations(FieldWriter& writer, const std::vector<OperationID>& operations)
        {
            writer.put_count(operations.size());
            for (const OperationID& operation : operations)
                writer.put_u32(operation.value);
        }

        /** @brief Reads the operations; reserves once, after the count passed its check. */
        void read_operations(FieldReader& reader, std::vector<OperationID>& operations)
        {
            const std::uint32_t count = reader.read_count(K_OPERATION_BYTES);
            operations.clear();
            operations.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index)
                operations.push_back(OperationID(reader.read_u32()));
        }

        /** @brief Returns the refusal of a text REGISTER cannot carry, naming its field. */
        std::optional<std::string> oversized(const std::string& field, const std::string& text)
        {
            if (text.size() <= K_MAX_STRING_BYTES)
                return std::nullopt;
            return field + " holds " + std::to_string(text.size()) +
                   " bytes; REGISTER carries at most " + std::to_string(K_MAX_STRING_BYTES);
        }
    } // namespace

    CodecStatus WorkerRegistration::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_string(build_id);
        writer.put_string(facts.name);
        writer.put_enum(facts.operating_system);
        put_devices(writer, facts.devices, profiles);
        put_labels(writer, facts.labels);
        put_operations(writer, operations);
        writer.put_u32(max_jobs);
        writer.put_u64(cache_budget);
        return writer.status();
    }

    DecodeResult WorkerRegistration::decode(SushiRuntime::span<const std::byte> payload,
                                            WorkerRegistration& out)
    {
        FieldReader reader(payload);
        out.build_id = std::string(reader.read_string());
        out.facts.name = std::string(reader.read_string());
        out.facts.operating_system =
            reader.read_enum(OperatingSystem::Unknown, OperatingSystem::Windows);
        read_devices(reader, out.facts.devices, out.profiles);
        read_labels(reader, out.facts.labels);
        read_operations(reader, out.operations);
        out.max_jobs = reader.read_u32();
        out.cache_budget = reader.read_u64();
        return reader.finish();
    }

    std::optional<std::string> unsendable_fact(const WorkerRegistration& registration)
    {
        const NodeFacts& facts = registration.facts;
        std::optional<std::string> problem = oversized("the worker name", facts.name);
        if (!problem)
            problem = oversized("the build id", registration.build_id);
        for (std::size_t index = 0; !problem && index < facts.devices.size(); ++index)
            problem = oversized("the name of device " + std::to_string(index),
                                facts.devices[index].name);
        for (std::size_t index = 0; !problem && index < facts.labels.size(); ++index)
        {
            const NodeLabel& label = facts.labels[index];
            const std::string named = "label '" + label.key.substr(0, K_QUOTED_KEY_BYTES) + "'";
            problem = oversized("the key of " + named, label.key);
            if (!problem)
                problem = oversized("the value of " + named, label.value);
        }
        return problem;
    }
} // namespace SushiRuntime::Distributed::Wire
