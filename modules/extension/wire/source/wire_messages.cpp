/**************************************************************************/
/* wire_messages.cpp                                                      */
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
 * @file wire_messages.cpp
 * @brief Encodes and decodes the sixteen messages of protocol version 5.
 * @author Mustafa Garip
 * @see modules/extension/wire/README.md
 */

#include <SushiRuntime/wire/wire_messages.hpp>

#include <utility>
#include <vector>

namespace SushiRuntime::Distributed::Wire
{
    namespace
    {
        /** @brief Holds the encoded size of one operation identifier. */
        constexpr std::size_t K_OP_ID_BYTES = 4;

        /** @brief Appends a global handle as its high word then its low word: 16 bytes. */
        void put_global_handle(FieldWriter& writer, GlobalHandle handle)
        {
            writer.put_u64(handle.to_high_word());
            writer.put_u64(handle.to_low_word());
        }

        /** @brief Reads a global handle written by put_global_handle(). */
        GlobalHandle read_global_handle(FieldReader& reader) noexcept
        {
            const std::uint64_t high = reader.read_u64();
            const std::uint64_t low = reader.read_u64();
            return GlobalHandle::from_words(high, low);
        }

        /** @brief Appends a handle as id, version, size: 28 bytes. */
        void put_handle(FieldWriter& writer, const BufferHandle& handle)
        {
            put_global_handle(writer, handle.id);
            writer.put_u32(handle.version);
            writer.put_u64(handle.size_bytes);
        }

        /** @brief Reads a handle. */
        BufferHandle read_handle(FieldReader& reader) noexcept
        {
            BufferHandle handle;
            handle.id = read_global_handle(reader);
            handle.version = reader.read_u32();
            handle.size_bytes = reader.read_u64();
            return handle;
        }

        /** @brief Holds the encoded size of a device key: backend, id kind, sixteen id bytes, ordinal. */
        constexpr std::size_t K_DEVICE_KEY_BYTES = 22;

        /** @brief Holds the smallest encoded size of a device profile: four numbers, an empty list, no power. */
        constexpr std::size_t K_DEVICE_PROFILE_MIN_BYTES = 37;

        /** @brief Holds the smallest encoded size of one device: kind, empty name, memory, key, profile. */
        constexpr std::size_t K_DEVICE_MIN_BYTES = 11 + K_DEVICE_KEY_BYTES + K_DEVICE_PROFILE_MIN_BYTES;

        /** @brief Holds the encoded size of one throughput: kind, rate. */
        constexpr std::size_t K_THROUGHPUT_BYTES = 12;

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

        /** @brief Appends a device profile: the four numbers, the throughputs behind their count, the power. */
        void put_device_profile(FieldWriter& writer, const HelloDeviceProfile& profile)
        {
            writer.put_u64(profile.capacity_bytes);
            writer.put_u64(profile.reserve_bytes);
            writer.put_f64(profile.memory_bandwidth);
            writer.put_f64(profile.base_throughput);
            writer.put_count(profile.throughputs.size());
            for (const HelloThroughput& throughput : profile.throughputs)
            {
                writer.put_u32(throughput.kind);
                writer.put_f64(throughput.operations_per_second);
            }
            writer.put_bool(profile.power_watts.has_value());
            if (profile.power_watts)
                writer.put_f64(*profile.power_watts);
        }

        /** @brief Reads a device profile; a number that is not finite or is negative fails with OutOfRange. */
        HelloDeviceProfile read_device_profile(FieldReader& reader)
        {
            HelloDeviceProfile profile;
            profile.capacity_bytes = reader.read_u64();
            profile.reserve_bytes = reader.read_u64();
            profile.memory_bandwidth = reader.read_f64_at_least_zero();
            profile.base_throughput = reader.read_f64_at_least_zero();
            const std::uint32_t count = reader.read_count(K_THROUGHPUT_BYTES);
            profile.throughputs.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                HelloThroughput throughput;
                throughput.kind = reader.read_u32();
                throughput.operations_per_second = reader.read_f64_at_least_zero();
                profile.throughputs.push_back(throughput);
            }
            if (reader.read_bool())
                profile.power_watts = reader.read_f64_at_least_zero();
            return profile;
        }

        /** @brief Holds the smallest encoded size of one label: two empty strings. */
        constexpr std::size_t K_LABEL_MIN_BYTES = 4;

        /** @brief Appends the devices of a HELLO behind their count. */
        void put_devices(FieldWriter& writer, const std::vector<HelloDevice>& devices)
        {
            writer.put_count(devices.size());
            for (const HelloDevice& device : devices)
            {
                writer.put_enum(device.kind);
                writer.put_string(device.name);
                writer.put_u64(device.memory_bytes);
                put_device_key(writer, device.key);
                put_device_profile(writer, device.profile);
            }
        }

        /** @brief Reads the devices of a HELLO; reserves once, after the count passed its check. */
        void read_devices(FieldReader& reader, std::vector<HelloDevice>& out)
        {
            const std::uint32_t count = reader.read_count(K_DEVICE_MIN_BYTES);
            out.clear();
            out.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                HelloDevice device;
                device.kind = reader.read_enum(DeviceKind::CPU, DeviceKind::Other);
                device.name = reader.read_string();
                device.memory_bytes = reader.read_u64();
                device.key = read_device_key(reader);
                device.profile = read_device_profile(reader);
                out.push_back(std::move(device));
            }
        }

        /** @brief Appends the labels of a HELLO behind their count. */
        void put_labels(FieldWriter& writer, const std::vector<HelloLabel>& labels)
        {
            writer.put_count(labels.size());
            for (const HelloLabel& label : labels)
            {
                writer.put_string(label.key);
                writer.put_string(label.value);
            }
        }

        /** @brief Reads the labels of a HELLO; reserves once, after the count passed its check. */
        void read_labels(FieldReader& reader, std::vector<HelloLabel>& out)
        {
            const std::uint32_t count = reader.read_count(K_LABEL_MIN_BYTES);
            out.clear();
            out.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                HelloLabel label;
                label.key = reader.read_string();
                label.value = reader.read_string();
                out.push_back(label);
            }
        }

        /** @brief Appends a list of handles behind its count. */
        void put_handles(FieldWriter& writer, const std::vector<BufferHandle>& handles)
        {
            writer.put_count(handles.size());
            for (const BufferHandle& handle : handles)
                put_handle(writer, handle);
        }

        /** @brief Reads a list of handles; reserves once, after the count passed its check. */
        void read_handles(FieldReader& reader, std::vector<BufferHandle>& out)
        {
            const std::uint32_t count = reader.read_count(K_BUFFER_HANDLE_BYTES);
            out.clear();
            out.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index)
                out.push_back(read_handle(reader));
        }

        /** @brief Appends the part outputs: a count, then each position and its runs. */
        void put_part_outputs(FieldWriter& writer, const std::vector<PartOutput>& outputs)
        {
            writer.put_count(outputs.size());
            for (const PartOutput& output : outputs)
            {
                writer.put_u32(output.position);
                writer.put_u64(output.runs.start);
                writer.put_u64(output.runs.run_length);
                writer.put_u64(output.runs.run_stride);
                writer.put_u64(output.runs.run_count);
            }
        }

        /** @brief Reads the part outputs put_part_outputs() wrote. */
        void read_part_outputs(FieldReader& reader, std::vector<PartOutput>& out)
        {
            const std::uint32_t count = reader.read_count(K_PART_OUTPUT_BYTES);
            out.clear();
            out.reserve(count);
            for (std::uint32_t index = 0; index < count; ++index)
            {
                PartOutput output;
                output.position = reader.read_u32();
                output.runs.start = reader.read_u64();
                output.runs.run_length = reader.read_u64();
                output.runs.run_stride = reader.read_u64();
                output.runs.run_count = reader.read_u64();
                out.push_back(output);
            }
        }

        /**
         * @brief Returns whether the part outputs of @p message agree with its outputs: none for a whole task, one
         *        per output for a part, each at a distinct operand position, each run set inside its output.
         */
        [[nodiscard]] bool part_outputs_fit(const TaskDispatchMessage& message)
        {
            if (message.runs_whole())
                return message.part_outputs.empty();
            if (message.part_outputs.size() != message.outputs.size())
                return false;
            const std::size_t operands = message.inputs.size() + message.outputs.size();
            std::vector<bool> taken(operands, false);
            for (std::size_t index = 0; index < message.part_outputs.size(); ++index)
            {
                const PartOutput& output = message.part_outputs[index];
                if (output.position >= operands || taken[output.position] ||
                    !runs_fit(output.runs, message.outputs[index].size_bytes))
                    return false;
                taken[output.position] = true;
            }
            return true;
        }
    } // namespace

    bool runs_fit(const ByteRuns& runs, std::uint64_t size_bytes) noexcept
    {
        if (runs.run_count == 0)
            return true;
        if (runs.run_count > K_MAX_PART_RUNS || runs.run_length == 0 || runs.run_length > size_bytes ||
            runs.start > size_bytes)
            return false;
        if (runs.run_count > 1 && runs.run_stride < runs.run_length)
            return false;
        // The last run's start is checked against the size before it is added to, so nothing overflows.
        const std::uint64_t steps = runs.run_count - 1;
        if (steps != 0 && runs.run_stride > (size_bytes - runs.start) / steps)
            return false;
        const std::uint64_t last_start = runs.start + steps * runs.run_stride;
        return last_start <= size_bytes - runs.run_length;
    }

    CodecStatus HelloMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_bytes({worker_nonce.data(), worker_nonce.size()});
        writer.put_string(build_id);
        writer.put_string(node_name);
        writer.put_enum(operating_system);
        put_devices(writer, devices);
        put_labels(writer, labels);
        return writer.status();
    }

    DecodeResult HelloMessage::decode(SushiRuntime::span<const std::byte> payload,
                                      HelloMessage& out)
    {
        FieldReader reader(payload);
        reader.read_bytes({out.worker_nonce.data(), out.worker_nonce.size()});
        out.build_id = reader.read_string();
        out.node_name = reader.read_string();
        out.operating_system =
            reader.read_enum(OperatingSystem::Unknown, OperatingSystem::Windows);
        read_devices(reader, out.devices);
        read_labels(reader, out.labels);
        return reader.finish();
    }

    CodecStatus ChallengeMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_bytes({master_nonce.data(), master_nonce.size()});
        writer.put_bytes({master_proof.data(), master_proof.size()});
        writer.put_u64(session_id);
        return writer.status();
    }

    DecodeResult ChallengeMessage::decode(SushiRuntime::span<const std::byte> payload,
                                          ChallengeMessage& out)
    {
        FieldReader reader(payload);
        reader.read_bytes({out.master_nonce.data(), out.master_nonce.size()});
        reader.read_bytes({out.master_proof.data(), out.master_proof.size()});
        out.session_id = reader.read_u64();
        return reader.finish();
    }

    CodecStatus ProofMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_bytes({worker_proof.data(), worker_proof.size()});
        writer.put_count(ops.size());
        for (const OperationID& op : ops)
            writer.put_u32(op.value);
        writer.put_u32(max_jobs);
        writer.put_u64(cache_budget);
        return writer.status();
    }

    DecodeResult ProofMessage::decode(SushiRuntime::span<const std::byte> payload,
                                      ProofMessage& out)
    {
        FieldReader reader(payload);
        reader.read_bytes({out.worker_proof.data(), out.worker_proof.size()});

        const std::uint32_t count = reader.read_count(K_OP_ID_BYTES);
        out.ops.clear();
        out.ops.reserve(count);
        for (std::uint32_t index = 0; index < count; ++index)
            out.ops.push_back(OperationID(reader.read_u32()));

        out.max_jobs = reader.read_u32();
        out.cache_budget = reader.read_u64();
        return reader.finish();
    }

    CodecStatus WelcomeMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_u32(worker_id);
        writer.put_u32(liveness_timeout_ms);
        writer.put_u32(ping_interval_ms);
        writer.put_u32(chunk_bytes);
        return writer.status();
    }

    DecodeResult WelcomeMessage::decode(SushiRuntime::span<const std::byte> payload,
                                        WelcomeMessage& out)
    {
        FieldReader reader(payload);
        out.worker_id = reader.read_u32();
        out.liveness_timeout_ms = reader.read_u32();
        out.ping_interval_ms = reader.read_u32();
        out.chunk_bytes = reader.read_u32();
        return reader.finish();
    }

    CodecStatus RejectMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_enum(reason);
        writer.put_u16(sender_version);
        writer.put_string(text);
        return writer.status();
    }

    DecodeResult RejectMessage::decode(SushiRuntime::span<const std::byte> payload,
                                       RejectMessage& out)
    {
        FieldReader reader(payload);
        out.reason = reader.read_enum(RejectReason::Version, RejectReason::Busy);
        out.sender_version = reader.read_u16();
        out.text = reader.read_string();
        return reader.finish();
    }

    CodecStatus GoodbyeMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_enum(reason);
        writer.put_string(text);
        return writer.status();
    }

    DecodeResult GoodbyeMessage::decode(SushiRuntime::span<const std::byte> payload,
                                        GoodbyeMessage& out)
    {
        FieldReader reader(payload);
        out.reason = reader.read_enum(GoodbyeReason::Shutdown, GoodbyeReason::Detach);
        out.text = reader.read_string();
        return reader.finish();
    }

    CodecStatus TaskDispatchMessage::encode(std::vector<std::byte>& out) const
    {
        if (name.size() > K_MAX_DISPATCH_NAME_BYTES || parameters.size() > parameter_limit())
            return CodecStatus::TooLong;

        FieldWriter writer(out);
        writer.put_u64(task_id);
        writer.put_u32(operation.value);
        writer.put_string(name);
        writer.put_u8(static_cast<std::uint8_t>(parameters.size()));
        for (const std::uint64_t parameter : parameters)
            writer.put_u64(parameter);
        put_handles(writer, inputs);
        put_handles(writer, outputs);
        writer.put_u32(device_index);
        writer.put_u64(part_first);
        writer.put_u64(part_last);
        put_part_outputs(writer, part_outputs);
        return writer.status();
    }

    DecodeResult TaskDispatchMessage::decode(SushiRuntime::span<const std::byte> payload,
                                             TaskDispatchMessage& out)
    {
        FieldReader reader(payload);
        out.task_id = reader.read_u64();
        out.operation = OperationID(reader.read_u32());
        out.name.assign(reader.read_string());
        const std::size_t count_at = payload.size() - reader.remaining();
        const std::uint8_t count =
            reader.read_u8_at_most(static_cast<std::uint8_t>(K_MAX_PART_DISPATCH_PARAMETERS));
        out.parameters.clear();
        for (std::size_t index = 0; index < count; ++index)
            out.parameters.push_back(reader.read_u64());
        read_handles(reader, out.inputs);
        read_handles(reader, out.outputs);
        out.device_index = reader.read_u32();
        out.part_first = reader.read_u64();
        out.part_last = reader.read_u64();
        if (reader.ok() && out.parameters.size() > out.parameter_limit())
            reader.fail(CodecStatus::OutOfRange, count_at);
        const std::size_t outputs_at = payload.size() - reader.remaining();
        read_part_outputs(reader, out.part_outputs);
        if (reader.ok() && !part_outputs_fit(out))
            reader.fail(CodecStatus::OutOfRange, outputs_at);
        return reader.finish();
    }

    CodecStatus TaskAcceptedMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_u64(task_id);
        return writer.status();
    }

    DecodeResult TaskAcceptedMessage::decode(SushiRuntime::span<const std::byte> payload,
                                             TaskAcceptedMessage& out)
    {
        FieldReader reader(payload);
        out.task_id = reader.read_u64();
        return reader.finish();
    }

    CodecStatus TaskResultMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_u64(task_id);
        writer.put_enum(status);
        put_handles(writer, outputs);
        return writer.status();
    }

    DecodeResult TaskResultMessage::decode(SushiRuntime::span<const std::byte> payload,
                                           TaskResultMessage& out)
    {
        FieldReader reader(payload);
        out.task_id = reader.read_u64();
        out.status =
            reader.read_enum(TaskResultStatus::Succeeded, TaskResultStatus::PartUnsupported);
        read_handles(reader, out.outputs);
        return reader.finish();
    }

    CodecStatus BufferRequestMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        put_global_handle(writer, id);
        writer.put_u32(version);
        return writer.status();
    }

    DecodeResult BufferRequestMessage::decode(SushiRuntime::span<const std::byte> payload,
                                              BufferRequestMessage& out)
    {
        FieldReader reader(payload);
        out.id = read_global_handle(reader);
        out.version = reader.read_u32();
        return reader.finish();
    }

    CodecStatus BufferChunkMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_enum(purpose);
        writer.put_u64(task_id);
        put_handle(writer, handle);
        writer.put_u64(offset);
        writer.put_bytes(data);
        return writer.status();
    }

    DecodeResult BufferChunkMessage::decode(SushiRuntime::span<const std::byte> payload,
                                            BufferChunkMessage& out)
    {
        FieldReader reader(payload);
        out.purpose = reader.read_enum(ChunkPurpose::PullReply, ChunkPurpose::TaskOutput);
        out.task_id = reader.read_u64();
        out.handle = read_handle(reader);
        out.offset = reader.read_u64();
        out.data = reader.read_rest();
        return reader.finish();
    }

    CodecStatus BufferAbortMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        put_global_handle(writer, id);
        writer.put_u32(version);
        writer.put_u64(task_id);
        writer.put_enum(reason);
        return writer.status();
    }

    DecodeResult BufferAbortMessage::decode(SushiRuntime::span<const std::byte> payload,
                                            BufferAbortMessage& out)
    {
        FieldReader reader(payload);
        out.id = read_global_handle(reader);
        out.version = reader.read_u32();
        out.task_id = reader.read_u64();
        out.reason = reader.read_enum(AbortReason::Stale, AbortReason::Gone);
        return reader.finish();
    }

    CodecStatus BufferReleaseMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        put_global_handle(writer, id);
        return writer.status();
    }

    DecodeResult BufferReleaseMessage::decode(SushiRuntime::span<const std::byte> payload,
                                              BufferReleaseMessage& out)
    {
        FieldReader reader(payload);
        out.id = read_global_handle(reader);
        return reader.finish();
    }

    CodecStatus PingMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_u64(token);
        return writer.status();
    }

    DecodeResult PingMessage::decode(SushiRuntime::span<const std::byte> payload,
                                     PingMessage& out)
    {
        FieldReader reader(payload);
        out.token = reader.read_u64();
        return reader.finish();
    }

    CodecStatus PongMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_u64(token);
        writer.put_u64(free_mem);
        return writer.status();
    }

    DecodeResult PongMessage::decode(SushiRuntime::span<const std::byte> payload,
                                     PongMessage& out)
    {
        FieldReader reader(payload);
        out.token = reader.read_u64();
        out.free_mem = reader.read_u64();
        return reader.finish();
    }

    CodecStatus HeartbeatMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_u32(queue_depth);
        writer.put_u64(oldest_held_task_id);
        writer.put_u64(cache_bytes);
        return writer.status();
    }

    DecodeResult HeartbeatMessage::decode(SushiRuntime::span<const std::byte> payload,
                                          HeartbeatMessage& out)
    {
        FieldReader reader(payload);
        out.queue_depth = reader.read_u32();
        out.oldest_held_task_id = reader.read_u64();
        out.cache_bytes = reader.read_u64();
        return reader.finish();
    }
} // namespace SushiRuntime::Distributed::Wire
