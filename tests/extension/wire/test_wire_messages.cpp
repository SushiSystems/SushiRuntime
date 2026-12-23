/**************************************************************************/
/* test_wire_messages.cpp                                                 */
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
 * @file test_wire_messages.cpp
 * @brief Tests the wire format of every message type.
 * @see tests/extension/wire/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <cstdint>
#include <cstring>
#include <initializer_list>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/wire/wire_codec.hpp>
#include <SushiRuntime/wire/wire_frame.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

#include "support/made_up_handle.hpp"


using namespace SushiRuntime;
using namespace SushiRuntime::Distributed::Wire;

namespace
{
    /** @brief Names a run of wire bytes. */
    using Bytes = std::vector<std::byte>;

    /** @brief Names a function that decodes a payload as one message type. */
    using DecodeFunction = DecodeResult (*)(SushiRuntime::span<const std::byte>);

    /** @brief Builds a byte vector from literal values. */
    Bytes bytes_of(std::initializer_list<unsigned> values)
    {
        Bytes bytes;
        bytes.reserve(values.size());
        for (unsigned value : values)
            bytes.push_back(static_cast<std::byte>(value));
        return bytes;
    }

    /** @brief Returns a read-only view of a byte vector. */
    SushiRuntime::span<const std::byte> view_of(const Bytes& bytes)
    {
        return { bytes.data(), bytes.size() };
    }

    /** @brief Returns the first count bytes in an allocation of exactly that size. */
    Bytes prefix_of(const Bytes& bytes, std::size_t count)
    {
        return Bytes(bytes.begin(), bytes.begin() + static_cast<std::ptrdiff_t>(count));
    }

    /** @brief Decodes a payload as Message and returns only the outcome. */
    template <typename Message>
    DecodeResult decode_as(SushiRuntime::span<const std::byte> payload)
    {
        Message message;
        return Message::decode(payload, message);
    }

    /**
     * @brief Checks that a message encodes to the golden bytes and that they decode.
     * @param golden Must outlive the returned message, whose views point into it.
     */
    template <typename Message>
    Message expect_golden(const Message& message, const Bytes& golden)
    {
        Bytes encoded;
        EXPECT_EQ(message.encode(encoded), CodecStatus::Ok);
        EXPECT_EQ(encoded, golden);

        Message decoded;
        const DecodeResult result = Message::decode(view_of(golden), decoded);
        EXPECT_EQ(result.status, CodecStatus::Ok);
        return decoded;
    }

    /** @brief Returns the WELCOME payload: worker 7, a session id, 5000 ms, 1000 ms, 256 KiB. */
    Bytes golden_welcome()
    {
        return bytes_of({
            0x07, 0x00, 0x00, 0x00,
            0x08, 0x07, 0x06, 0x05, 0x04, 0x03, 0x02, 0x01,
            0x88, 0x13, 0x00, 0x00,
            0xE8, 0x03, 0x00, 0x00,
            0x00, 0x00, 0x04, 0x00,
        });
    }

    /** @brief Returns the REJECT payload: version, sender version 4, "v4". */
    Bytes golden_reject()
    {
        return bytes_of({
            0x01,
            0x04, 0x00,
            0x02, 0x00, 0x76, 0x34,
        });
    }

    /** @brief Returns the GOODBYE payload: liveness, "bye". */
    Bytes golden_goodbye()
    {
        return bytes_of({
            0x02,
            0x03, 0x00, 0x62, 0x79, 0x65,
        });
    }

    /**
     * @brief Returns a handle whose six fields all differ, so a swapped word shows in the bytes.
     *
     * Universe 0x11223344, machine 0x0506, buffer, the DoNotCache flag, generation 7 and slot
     * 0x0A0B0C0D.
     */
    GlobalHandle known_handle()
    {
        return GlobalHandle(0x11223344u, 0x0506u, HandleKind::Buffer, HandleFlags::DoNotCache, 7u,
                            0x0A0B0C0Du);
    }

    /**
     * @brief Returns the TASK_DISPATCH payload: task 42, two parameters, three handles, device 2, part [4, 12),
     *        whose output at position 2 takes two runs of 32 bytes from byte 16, 64 bytes apart.
     */
    Bytes golden_task_dispatch()
    {
        return bytes_of({
            0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x0D, 0xF0, 0xFE, 0xCA,
            0x04, 0x00, 0x61, 0x78, 0x70, 0x79,
            0x02,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x04, 0x40,
            0x09, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x02, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x06, 0x05, 0x44, 0x33, 0x22, 0x11,
            0x0D, 0x0C, 0x0B, 0x0A, 0x07, 0x00, 0x00, 0x00,
            0x03, 0x00, 0x00, 0x00,
            0x00, 0x01, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x02, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00,
            0x00, 0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00,
            0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x02, 0x00, 0x00, 0x00,
            0x04, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x0C, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01, 0x00, 0x00, 0x00,
            0x02, 0x00, 0x00, 0x00,
            0x10, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x20, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x02, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        });
    }

    /** @brief Returns the TASK_ACCEPTED payload: task 42. */
    Bytes golden_task_accepted()
    {
        return bytes_of({ 0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00 });
    }

    /** @brief Returns the TASK_RESULT payload: task 42, succeeded, one output at version 2. */
    Bytes golden_task_result()
    {
        return bytes_of({
            0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x01,
            0x01, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
            0x02, 0x00, 0x00, 0x00,
            0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
        });
    }

    /** @brief Returns the BUFFER_REQUEST payload: buffer 5 at version 9. */
    Bytes golden_buffer_request()
    {
        return bytes_of({
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x05, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
            0x09, 0x00, 0x00, 0x00,
        });
    }

    /** @brief Returns the BUFFER_CHUNK payload: task output, task 42, offset 64, four bytes. */
    Bytes golden_buffer_chunk()
    {
        return bytes_of({
            0x02,
            0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x03, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
            0x02, 0x00, 0x00, 0x00,
            0x80, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x40, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0xDE, 0xAD, 0xBE, 0xEF,
        });
    }

    /** @brief Returns the BUFFER_ABORT payload: buffer 5, version 9, task 42, gone. */
    Bytes golden_buffer_abort()
    {
        return bytes_of({
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x05, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
            0x09, 0x00, 0x00, 0x00,
            0x2A, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x02,
        });
    }

    /** @brief Returns the BUFFER_RELEASE payload: buffer 5. */
    Bytes golden_buffer_release()
    {
        return bytes_of({
            0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x05, 0x00, 0x00, 0x00, 0x01, 0x00, 0x00, 0x00,
        });
    }

    /** @brief Returns the PING payload: token 0x1122334455667788. */
    Bytes golden_ping()
    {
        return bytes_of({ 0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11 });
    }

    /** @brief Returns the PONG payload: the same token, 2 GiB free. */
    Bytes golden_pong()
    {
        return bytes_of({
            0x88, 0x77, 0x66, 0x55, 0x44, 0x33, 0x22, 0x11,
            0x00, 0x00, 0x00, 0x80, 0x00, 0x00, 0x00, 0x00,
        });
    }

    /** @brief Returns the HEARTBEAT payload: depth 3, oldest task 41, 1 MiB cached. */
    Bytes golden_heartbeat()
    {
        return bytes_of({
            0x03, 0x00, 0x00, 0x00,
            0x29, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00, 0x00,
            0x00, 0x00, 0x10, 0x00, 0x00, 0x00, 0x00, 0x00,
        });
    }

    /** @brief Holds one golden payload with its type and its decoder. */
    struct GoldenCase
    {
        /** @brief Holds the type byte the payload travels under. */
        MessageType type;

        /** @brief Holds the payload bytes. */
        Bytes payload;

        /** @brief Holds the decoder of the payload's message. */
        DecodeFunction decode;
    };

    /** @brief Returns the golden payload of every message of wire_messages.hpp. */
    std::vector<GoldenCase> golden_cases()
    {
        return {
            { MessageType::Welcome, golden_welcome(), &decode_as<WelcomeMessage> },
            { MessageType::Reject, golden_reject(), &decode_as<RejectMessage> },
            { MessageType::Goodbye, golden_goodbye(), &decode_as<GoodbyeMessage> },
            { MessageType::TaskDispatch, golden_task_dispatch(),
              &decode_as<TaskDispatchMessage> },
            { MessageType::TaskAccepted, golden_task_accepted(),
              &decode_as<TaskAcceptedMessage> },
            { MessageType::TaskResult, golden_task_result(), &decode_as<TaskResultMessage> },
            { MessageType::BufferRequest, golden_buffer_request(),
              &decode_as<BufferRequestMessage> },
            { MessageType::BufferChunk, golden_buffer_chunk(), &decode_as<BufferChunkMessage> },
            { MessageType::BufferAbort, golden_buffer_abort(), &decode_as<BufferAbortMessage> },
            { MessageType::BufferRelease, golden_buffer_release(),
              &decode_as<BufferReleaseMessage> },
            { MessageType::Ping, golden_ping(), &decode_as<PingMessage> },
            { MessageType::Pong, golden_pong(), &decode_as<PongMessage> },
            { MessageType::Heartbeat, golden_heartbeat(), &decode_as<HeartbeatMessage> },
        };
    }

    /** @brief Decodes a frame header after one of its bytes is replaced. */
    FrameStatus header_status_with_byte(std::size_t offset, unsigned value, FrameHeader& out)
    {
        Bytes header = bytes_of({ 0x53, 0x52, 0x44, 0x50, 0x07, 0x00, 0x0E, 0x00, 0x08, 0x00,
                                  0x00, 0x00 });
        header[offset] = static_cast<std::byte>(value);
        return decode_frame_header(view_of(header), out);
    }

    /** @brief Decodes a payload after one of its bytes is replaced. */
    template <typename Message>
    DecodeResult decode_with_byte(Bytes payload, std::size_t offset, unsigned value)
    {
        payload[offset] = static_cast<std::byte>(value);
        return decode_as<Message>(view_of(payload));
    }
}


/** @brief Tests the WELCOME bytes. */
TEST(Small_WireFormat, GoldenBytes_Welcome)
{
    WelcomeMessage message;
    message.worker_id = 7;
    message.session_id = 0x0102030405060708ull;
    message.liveness_timeout_ms = 5000;
    message.ping_interval_ms = 1000;
    message.chunk_bytes = 256u * 1024u;

    const Bytes golden = golden_welcome();
    const WelcomeMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.worker_id, 7u);
    EXPECT_EQ(decoded.session_id, 0x0102030405060708ull);
    EXPECT_EQ(decoded.liveness_timeout_ms, 5000u);
    EXPECT_EQ(decoded.ping_interval_ms, 1000u);
    EXPECT_EQ(decoded.chunk_bytes, 256u * 1024u);
}

/** @brief Tests the REJECT bytes, whose layout is frozen across versions. */
TEST(Small_WireFormat, GoldenBytes_Reject)
{
    RejectMessage message;
    message.reason = RejectReason::Version;
    message.sender_version = 4;
    message.text = "v4";

    const Bytes golden = golden_reject();
    const RejectMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.reason, RejectReason::Version);
    EXPECT_EQ(decoded.sender_version, 4u);
    EXPECT_EQ(decoded.text, "v4");
}

/** @brief Tests the GOODBYE bytes, whose layout is frozen across versions. */
TEST(Small_WireFormat, GoldenBytes_Goodbye)
{
    GoodbyeMessage message;
    message.reason = GoodbyeReason::Liveness;
    message.text = "bye";

    const Bytes golden = golden_goodbye();
    const GoodbyeMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.reason, GoodbyeReason::Liveness);
    EXPECT_EQ(decoded.text, "bye");
}

/** @brief Tests the TASK_DISPATCH bytes; the six zero parameters stay off the wire. */
TEST(Small_WireFormat, GoldenBytes_TaskDispatch)
{
    TaskDispatchMessage message;
    message.task_id = 42;
    message.operation = OperationID(0xCAFEF00Du);
    message.name = "axpy";
    message.parameters = { 0x4004000000000000ull, 9 };
    message.inputs = { BufferHandle{ known_handle(), 3, 256 },
                       BufferHandle{ TestSupport::made_up_handle(2), 1, 512 } };
    message.outputs = { BufferHandle{ TestSupport::made_up_handle(3), 1, 128 } };
    message.device_index = 2;
    message.part_first = 4;
    message.part_last = 12;
    message.part_outputs = { PartOutput{ 2, ByteRuns{ 16, 32, 64, 2 } } };

    const Bytes golden = golden_task_dispatch();
    const TaskDispatchMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.task_id, 42u);
    EXPECT_EQ(decoded.operation.value, 0xCAFEF00Du);
    EXPECT_EQ(decoded.name, "axpy");
    EXPECT_EQ(decoded.parameters, (std::vector<std::uint64_t>{ 0x4004000000000000ull, 9 }));
    ASSERT_EQ(decoded.inputs.size(), 2u);
    EXPECT_EQ(decoded.inputs[0].id, known_handle());
    EXPECT_EQ(decoded.inputs[0].version, 3u);
    EXPECT_EQ(decoded.inputs[0].size_bytes, 256u);
    EXPECT_EQ(decoded.inputs[1].id, TestSupport::made_up_handle(2));
    EXPECT_EQ(decoded.inputs[1].version, 1u);
    EXPECT_EQ(decoded.inputs[1].size_bytes, 512u);
    ASSERT_EQ(decoded.outputs.size(), 1u);
    EXPECT_EQ(decoded.outputs[0].id, TestSupport::made_up_handle(3));
    EXPECT_EQ(decoded.outputs[0].version, 1u);
    EXPECT_EQ(decoded.outputs[0].size_bytes, 128u);
    EXPECT_EQ(decoded.device_index, 2u);
    EXPECT_EQ(decoded.part_first, 4u);
    EXPECT_EQ(decoded.part_last, 12u);
    ASSERT_EQ(decoded.part_outputs.size(), 1u);
    EXPECT_EQ(decoded.part_outputs[0], (PartOutput{ 2, ByteRuns{ 16, 32, 64, 2 } }));
    EXPECT_FALSE(decoded.runs_whole());
}

namespace
{
    /** @brief Returns a part dispatch of one 128-byte output at position 0 whose runs are @p runs. */
    TaskDispatchMessage part_dispatch_writing(const ByteRuns& runs)
    {
        TaskDispatchMessage message;
        message.task_id = 3;
        message.operation = OperationID(5);
        message.outputs = { BufferHandle{ TestSupport::made_up_handle(3), 1, 128 } };
        message.part_first = 0;
        message.part_last = 4;
        message.part_outputs = { PartOutput{ 0, runs } };
        return message;
    }

    /** @brief Encodes @p message and returns the status of decoding it again. */
    CodecStatus round_trip_status(const TaskDispatchMessage& message)
    {
        Bytes payload;
        EXPECT_EQ(message.encode(payload), CodecStatus::Ok);
        TaskDispatchMessage decoded;
        return TaskDispatchMessage::decode(view_of(payload), decoded).status;
    }
} // namespace

/** @brief Tests that a part's runs that end past their output's size are refused on decode. */
TEST(Small_WireFormat, APartOutputWhoseRunsPassTheBufferIsRefused)
{
    EXPECT_EQ(round_trip_status(part_dispatch_writing(ByteRuns{ 64, 32, 64, 2 })), CodecStatus::OutOfRange);
}

/** @brief Tests that a part output declaring more runs than K_MAX_PART_RUNS is refused on decode. */
TEST(Small_WireFormat, APartOutputOverTheRunCapIsRefused)
{
    EXPECT_EQ(round_trip_status(part_dispatch_writing(ByteRuns{ 0, 1, 1, K_MAX_PART_RUNS + 1 })), CodecStatus::OutOfRange);
}

/** @brief Tests that overlapping runs, a stride below the run length, are refused on decode. */
TEST(Small_WireFormat, OverlappingPartRunsAreRefused)
{
    EXPECT_EQ(round_trip_status(part_dispatch_writing(ByteRuns{ 0, 32, 16, 2 })), CodecStatus::OutOfRange);
}

/** @brief Tests that a part names one part output per output, and a whole task names none. */
TEST(Small_WireFormat, PartOutputsMatchTheOutputsOfAPartAndAreAbsentFromAWholeTask)
{
    TaskDispatchMessage missing = part_dispatch_writing(ByteRuns{ 0, 32, 32, 2 });
    missing.part_outputs.clear();
    EXPECT_EQ(round_trip_status(missing), CodecStatus::OutOfRange);

    TaskDispatchMessage whole = part_dispatch_writing(ByteRuns{ 0, 32, 32, 2 });
    whole.part_first = 0;
    whole.part_last = 0;
    EXPECT_EQ(round_trip_status(whole), CodecStatus::OutOfRange);

    EXPECT_EQ(round_trip_status(part_dispatch_writing(ByteRuns{ 0, 32, 32, 2 })), CodecStatus::Ok);
}

namespace
{
    /** @brief Returns the words 1 to @p count, each its own position plus one. */
    std::vector<std::uint64_t> counted_words(std::size_t count)
    {
        std::vector<std::uint64_t> words(count);
        for (std::size_t index = 0; index < count; ++index)
            words[index] = index + 1;
        return words;
    }

    /**
     * @brief Returns @p message encoded with @p count parameters written over its count byte, so the
     *        frame carries more words than encode() allows.
     */
    Bytes payload_with_parameters(TaskDispatchMessage message, std::size_t count)
    {
        message.parameters.clear();
        Bytes payload;
        EXPECT_EQ(message.encode(payload), CodecStatus::Ok);
        // The count byte follows the task id (8), the operation (4) and the empty name's length (2).
        const std::size_t count_at = 14;
        payload[count_at] = static_cast<std::byte>(count);
        Bytes words;
        for (const std::uint64_t word : counted_words(count))
            for (std::size_t shift = 0; shift < 64; shift += 8)
                words.push_back(static_cast<std::byte>((word >> shift) & 0xFFu));
        payload.insert(payload.begin() + count_at + 1, words.begin(), words.end());
        return payload;
    }
} // namespace

/** @brief Tests that a part dispatch carrying K_MAX_PART_DISPATCH_PARAMETERS words round-trips in order. */
TEST(Small_WireFormat, APartDispatchAtTheSplitCapRoundTripsEveryWordInOrder)
{
    TaskDispatchMessage message = part_dispatch_writing(ByteRuns{ 0, 32, 32, 2 });
    message.parameters = counted_words(K_MAX_PART_DISPATCH_PARAMETERS);
    Bytes payload;
    ASSERT_EQ(message.encode(payload), CodecStatus::Ok);

    TaskDispatchMessage decoded;
    ASSERT_EQ(TaskDispatchMessage::decode(view_of(payload), decoded).status, CodecStatus::Ok);

    EXPECT_EQ(decoded.parameters, counted_words(K_MAX_PART_DISPATCH_PARAMETERS));
}

/** @brief Tests that a part dispatch one word past K_MAX_PART_DISPATCH_PARAMETERS is refused on decode. */
TEST(Small_WireFormat, APartDispatchPastTheSplitCapIsRefused)
{
    const Bytes payload = payload_with_parameters(part_dispatch_writing(ByteRuns{ 0, 32, 32, 2 }),
                                                  K_MAX_PART_DISPATCH_PARAMETERS + 1);
    TaskDispatchMessage decoded;

    EXPECT_EQ(TaskDispatchMessage::decode(view_of(payload), decoded).status, CodecStatus::OutOfRange);
}

/** @brief Tests that a whole-task dispatch one word past K_MAX_DISPATCH_PARAMETERS is refused on decode. */
TEST(Small_WireFormat, AWholeTaskDispatchPastTheNodeCapIsRefused)
{
    TaskDispatchMessage whole;
    whole.task_id = 7;
    whole.operation = OperationID(5);
    const Bytes payload = payload_with_parameters(whole, K_MAX_DISPATCH_PARAMETERS + 1);
    TaskDispatchMessage decoded;

    EXPECT_EQ(TaskDispatchMessage::decode(view_of(payload), decoded).status, CodecStatus::OutOfRange);
}

/** @brief Tests that a TASK_DISPATCH with no range round-trips as a task that runs whole. */
TEST(Small_WireFormat, ATaskDispatchWithNoRangeRunsWhole)
{
    TaskDispatchMessage message;
    message.task_id = 7;
    message.operation = OperationID(5);
    Bytes payload;
    ASSERT_EQ(message.encode(payload), CodecStatus::Ok);

    TaskDispatchMessage decoded;
    decoded.part_last = 99;
    ASSERT_EQ(TaskDispatchMessage::decode(view_of(payload), decoded).status, CodecStatus::Ok);

    EXPECT_TRUE(decoded.runs_whole());
}

/**
 * @brief Tests the whole TASK_DISPATCH frame at version 7: the header, then a payload that names
 *        its first input by a GlobalHandle of two little-endian words.
 */
TEST(Small_WireFormat, TaskDispatchFrameAtVersionSevenCarriesTheGlobalHandle)
{
    TaskDispatchMessage message;
    message.task_id = 42;
    message.operation = OperationID(0xCAFEF00Du);
    message.name = "axpy";
    message.parameters = { 0x4004000000000000ull, 9 };
    message.inputs = { BufferHandle{ known_handle(), 3, 256 },
                       BufferHandle{ TestSupport::made_up_handle(2), 1, 512 } };
    message.outputs = { BufferHandle{ TestSupport::made_up_handle(3), 1, 128 } };
    message.device_index = 2;
    message.part_first = 4;
    message.part_last = 12;
    message.part_outputs = { PartOutput{ 2, ByteRuns{ 16, 32, 64, 2 } } };

    Bytes expected = bytes_of({ 0x53, 0x52, 0x44, 0x50, 0x07, 0x00, 0x07, 0x00, 0xBB, 0x00,
                                0x00, 0x00 });
    const Bytes payload = golden_task_dispatch();
    expected.insert(expected.end(), payload.begin(), payload.end());

    Bytes frame;
    ASSERT_EQ(append_frame(message, 0, frame), CodecStatus::Ok);
    EXPECT_EQ(frame, expected);

    FrameHeader header;
    ASSERT_EQ(decode_frame_header(view_of(frame), header), FrameStatus::Ok);
    EXPECT_EQ(header.version, 7u);
    EXPECT_EQ(header.payload_length, payload.size());

    TaskDispatchMessage decoded;
    const span<const std::byte> body(frame.data() + K_FRAME_HEADER_BYTES,
                                     frame.size() - K_FRAME_HEADER_BYTES);
    ASSERT_EQ(TaskDispatchMessage::decode(body, decoded).status, CodecStatus::Ok);
    ASSERT_EQ(decoded.inputs.size(), 2u);
    EXPECT_EQ(decoded.inputs[0].id, known_handle());
    EXPECT_EQ(decoded.inputs[0].id.universe(), 0x11223344u);
    EXPECT_EQ(decoded.inputs[0].id.machine(), 0x0506u);
    EXPECT_EQ(decoded.inputs[0].id.generation(), 7u);
    EXPECT_EQ(decoded.inputs[0].id.slot(), 0x0A0B0C0Du);
}

/** @brief Tests that a frame of version 4 is refused by the version check of this build. */
TEST(Small_WireFormat, AFrameAtVersionFourIsRefusedAsAMismatch)
{
    const Bytes version_four = bytes_of({ 0x53, 0x52, 0x44, 0x50, 0x04, 0x00, 0x07, 0x00, 0x00,
                                          0x00, 0x00, 0x00 });
    FrameHeader header;

    ASSERT_EQ(decode_frame_header(view_of(version_four), header), FrameStatus::VersionMismatch);
    EXPECT_EQ(header.version, 4u);
    EXPECT_FALSE(check_protocol_version(header.version).has_value());
}

/** @brief Tests the TASK_ACCEPTED bytes. */
TEST(Small_WireFormat, GoldenBytes_TaskAccepted)
{
    TaskAcceptedMessage message;
    message.task_id = 42;

    const Bytes golden = golden_task_accepted();
    const TaskAcceptedMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.task_id, 42u);
}

/** @brief Tests that a TASK_RESULT carries PartUnsupported, the status of a part a worker cannot run. */
TEST(Small_WireFormat, TaskResultCarriesPartUnsupported)
{
    TaskResultMessage message;
    message.task_id = 7;
    message.status = TaskResultStatus::PartUnsupported;
    Bytes payload;
    ASSERT_EQ(message.encode(payload), CodecStatus::Ok);

    TaskResultMessage decoded;
    ASSERT_EQ(TaskResultMessage::decode(view_of(payload), decoded).status, CodecStatus::Ok);
    EXPECT_EQ(decoded.status, TaskResultStatus::PartUnsupported);
}

/** @brief Tests the TASK_RESULT bytes. */
TEST(Small_WireFormat, GoldenBytes_TaskResult)
{
    TaskResultMessage message;
    message.task_id = 42;
    message.status = TaskResultStatus::Succeeded;
    message.outputs = { BufferHandle{ TestSupport::made_up_handle(3), 2, 128 } };

    const Bytes golden = golden_task_result();
    const TaskResultMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.task_id, 42u);
    EXPECT_EQ(decoded.status, TaskResultStatus::Succeeded);
    ASSERT_EQ(decoded.outputs.size(), 1u);
    EXPECT_EQ(decoded.outputs[0].id, TestSupport::made_up_handle(3));
    EXPECT_EQ(decoded.outputs[0].version, 2u);
    EXPECT_EQ(decoded.outputs[0].size_bytes, 128u);
}

/** @brief Tests the BUFFER_REQUEST bytes. */
TEST(Small_WireFormat, GoldenBytes_BufferRequest)
{
    BufferRequestMessage message;
    message.id = TestSupport::made_up_handle(5);
    message.version = 9;

    const Bytes golden = golden_buffer_request();
    const BufferRequestMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.id, TestSupport::made_up_handle(5));
    EXPECT_EQ(decoded.version, 9u);
}

/** @brief Tests the BUFFER_CHUNK bytes; the data runs to the end of the payload. */
TEST(Small_WireFormat, GoldenBytes_BufferChunk)
{
    const Bytes data = bytes_of({ 0xDE, 0xAD, 0xBE, 0xEF });
    BufferChunkMessage message;
    message.purpose = ChunkPurpose::TaskOutput;
    message.task_id = 42;
    message.handle = BufferHandle{ TestSupport::made_up_handle(3), 2, 128 };
    message.offset = 64;
    message.data = view_of(data);

    const Bytes golden = golden_buffer_chunk();
    const BufferChunkMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.purpose, ChunkPurpose::TaskOutput);
    EXPECT_EQ(decoded.task_id, 42u);
    EXPECT_EQ(decoded.handle.id, TestSupport::made_up_handle(3));
    EXPECT_EQ(decoded.handle.version, 2u);
    EXPECT_EQ(decoded.handle.size_bytes, 128u);
    EXPECT_EQ(decoded.offset, 64u);
    ASSERT_EQ(decoded.data.size(), data.size());
    EXPECT_EQ(std::memcmp(decoded.data.data(), data.data(), data.size()), 0);
    EXPECT_EQ(golden.size(), BufferChunkMessage::K_PREFIX_BYTES + data.size());
}

/** @brief Tests the BUFFER_ABORT bytes. */
TEST(Small_WireFormat, GoldenBytes_BufferAbort)
{
    BufferAbortMessage message;
    message.id = TestSupport::made_up_handle(5);
    message.version = 9;
    message.task_id = 42;
    message.reason = AbortReason::Gone;

    const Bytes golden = golden_buffer_abort();
    const BufferAbortMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.id, TestSupport::made_up_handle(5));
    EXPECT_EQ(decoded.version, 9u);
    EXPECT_EQ(decoded.task_id, 42u);
    EXPECT_EQ(decoded.reason, AbortReason::Gone);
}

/** @brief Tests the BUFFER_RELEASE bytes. */
TEST(Small_WireFormat, GoldenBytes_BufferRelease)
{
    BufferReleaseMessage message;
    message.id = TestSupport::made_up_handle(5);

    const Bytes golden = golden_buffer_release();
    const BufferReleaseMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.id, TestSupport::made_up_handle(5));
}

/** @brief Tests the PING bytes. */
TEST(Small_WireFormat, GoldenBytes_Ping)
{
    PingMessage message;
    message.token = 0x1122334455667788ull;

    const Bytes golden = golden_ping();
    const PingMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.token, 0x1122334455667788ull);
}

/** @brief Tests the PONG bytes. */
TEST(Small_WireFormat, GoldenBytes_Pong)
{
    PongMessage message;
    message.token = 0x1122334455667788ull;
    message.free_mem = 0x80000000ull;

    const Bytes golden = golden_pong();
    const PongMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.token, 0x1122334455667788ull);
    EXPECT_EQ(decoded.free_mem, 0x80000000ull);
}

/** @brief Tests the HEARTBEAT bytes. */
TEST(Small_WireFormat, GoldenBytes_Heartbeat)
{
    HeartbeatMessage message;
    message.queue_depth = 3;
    message.oldest_held_task_id = 41;
    message.cache_bytes = 0x100000ull;

    const Bytes golden = golden_heartbeat();
    const HeartbeatMessage decoded = expect_golden(message, golden);
    EXPECT_EQ(decoded.queue_depth, 3u);
    EXPECT_EQ(decoded.oldest_held_task_id, 41u);
    EXPECT_EQ(decoded.cache_bytes, 0x100000ull);
}

namespace
{
    /** @brief Names a golden case by its message type in a test report. */
    std::string name_of_golden(const ::testing::TestParamInfo<GoldenCase>& info)
    {
        return message_type_name(info.param.type);
    }

    /** @brief Checks that every strict prefix of a payload is refused, bar a cut chunk's data. */
    void expect_every_payload_prefix_fails(const GoldenCase& golden)
    {
        for (std::size_t length = 0; length < golden.payload.size(); ++length)
        {
            const Bytes prefix = prefix_of(golden.payload, length);
            const DecodeResult result = golden.decode(view_of(prefix));
            // A chunk cut inside its data is a shorter chunk; the frame length catches it.
            const bool cut_inside_chunk_data = golden.type == MessageType::BufferChunk
                                               && length >= BufferChunkMessage::K_PREFIX_BYTES;
            EXPECT_EQ(result.ok(), cut_inside_chunk_data) << "payload prefix " << length;
            EXPECT_LE(result.offset, length);
        }
    }

    /** @brief Checks that every strict prefix of a whole frame is short or a cut payload. */
    void expect_every_frame_prefix_is_short(const GoldenCase& golden)
    {
        Bytes frame;
        const auto payload_length = static_cast<std::uint32_t>(golden.payload.size());
        append_frame_header(FrameHeader{ K_PROTOCOL_VERSION, golden.type, 0, payload_length },
                            frame);
        frame.insert(frame.end(), golden.payload.begin(), golden.payload.end());

        for (std::size_t length = 0; length < frame.size(); ++length)
        {
            const Bytes prefix = prefix_of(frame, length);
            FrameHeader header;
            const FrameStatus status = decode_frame_header(view_of(prefix), header);
            if (length < K_FRAME_HEADER_BYTES)
            {
                EXPECT_EQ(status, FrameStatus::Truncated) << "frame prefix " << length;
                continue;
            }
            ASSERT_EQ(status, FrameStatus::Ok) << "frame prefix " << length;
            EXPECT_LT(length - K_FRAME_HEADER_BYTES, header.payload_length);
        }
    }
} // namespace

/** @brief Runs a test once per message type, over its golden payload. */
class Small_WireTruncation : public ::testing::TestWithParam<GoldenCase>
{
};

/** @brief Tests that every strict prefix of a golden payload is refused. */
TEST_P(Small_WireTruncation, EveryPayloadPrefixFailsCleanly)
{
    ASSERT_TRUE(GetParam().decode(view_of(GetParam().payload)).ok());

    expect_every_payload_prefix_fails(GetParam());
}

/** @brief Tests that every strict prefix of a golden frame is short of its header or payload. */
TEST_P(Small_WireTruncation, EveryFramePrefixIsShort)
{
    expect_every_frame_prefix_is_short(GetParam());
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_WireTruncation, ::testing::ValuesIn(golden_cases()),
                         name_of_golden);

/** @brief Tests that a bool outside 0 and 1 is refused at its offset. */
TEST(Small_WireFormat, ABoolOutsideZeroAndOneIsRefused)
{
    const Bytes bools = bytes_of({ 0x00, 0x01, 0x02 });
    FieldReader reader(view_of(bools));
    ASSERT_FALSE(reader.read_bool());
    ASSERT_TRUE(reader.read_bool());
    ASSERT_TRUE(reader.ok());

    EXPECT_FALSE(reader.read_bool());

    const DecodeResult result = reader.finish();
    EXPECT_EQ(result.status, CodecStatus::OutOfRange);
    EXPECT_EQ(result.offset, 2u);
}

namespace
{
    /** @brief Holds a decode that must refuse an enumeration byte outside its range. */
    struct EnumRow
    {
        const char* meaning;          /**< Names the row in a test report. */
        DecodeResult (*decode)();     /**< Decodes a golden payload with one byte replaced. */
        std::size_t offset;           /**< The offset of the replaced byte. */
    };

    /** @brief Names an enumeration row by its meaning in a test report. */
    std::string name_of_enum(const ::testing::TestParamInfo<EnumRow>& info)
    {
        return info.param.meaning;
    }

    const EnumRow K_ENUM_ROWS[] = {
        {"RejectReasonZero",
         [] { return decode_with_byte<RejectMessage>(golden_reject(), 0, 0); }, 0},
        {"RejectReasonFive",
         [] { return decode_with_byte<RejectMessage>(golden_reject(), 0, 5); }, 0},
        {"GoodbyeReasonFour",
         [] { return decode_with_byte<GoodbyeMessage>(golden_goodbye(), 0, 4); }, 0},
        {"DispatchParameterCountThirtyThree",
         [] { return decode_with_byte<TaskDispatchMessage>(golden_task_dispatch(), 18, 33); }, 18},
        {"TaskResultStatusZero",
         [] { return decode_with_byte<TaskResultMessage>(golden_task_result(), 8, 0); }, 8},
        {"TaskResultStatusEight",
         [] { return decode_with_byte<TaskResultMessage>(golden_task_result(), 8, 8); }, 8},
        {"ChunkPurposeThree",
         [] { return decode_with_byte<BufferChunkMessage>(golden_buffer_chunk(), 0, 3); }, 0},
        {"AbortReasonThree",
         [] { return decode_with_byte<BufferAbortMessage>(golden_buffer_abort(), 28, 3); }, 28},
    };
} // namespace

/** @brief Runs a test once per enumeration byte outside its range. */
class Small_WireEnumRange : public ::testing::TestWithParam<EnumRow>
{
};

/** @brief Tests that a value outside its enumeration is refused at the byte's offset. */
TEST_P(Small_WireEnumRange, IsRefusedAtItsOffset)
{
    const DecodeResult result = GetParam().decode();

    EXPECT_EQ(result.status, CodecStatus::OutOfRange);
    EXPECT_EQ(result.offset, GetParam().offset);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_WireEnumRange, ::testing::ValuesIn(K_ENUM_ROWS),
                         name_of_enum);

namespace
{
    /** @brief Holds a header with one byte replaced and the status it must get. */
    struct HeaderByteRow
    {
        const char* meaning;   /**< Names the row in a test report. */
        std::size_t offset;    /**< The offset of the replaced byte. */
        unsigned value;        /**< The replacement. */
        FrameStatus expected;  /**< The status the header decode must return. */
    };

    /** @brief Names a header row by its meaning in a test report. */
    std::string name_of_header_byte(const ::testing::TestParamInfo<HeaderByteRow>& info)
    {
        return info.param.meaning;
    }

    const HeaderByteRow K_HEADER_BYTE_ROWS[] = {
        {"MagicChanged", 0, 0x54, FrameStatus::BadMagic},
        {"TypeZero", 6, 0x00, FrameStatus::UnknownType},
        {"TypeEighteen", 6, 0x12, FrameStatus::UnknownType},
        {"FlagsTwo", 7, 0x02, FrameStatus::ReservedFlags},
        {"LastChunkFlagOnAPing", 7, 0x01, FrameStatus::ReservedFlags},
    };
} // namespace

/** @brief Runs a test once per header field outside its range. */
class Small_WireHeaderRange : public ::testing::TestWithParam<HeaderByteRow>
{
};

/** @brief Tests that a header field outside its range gets the status of that field. */
TEST_P(Small_WireHeaderRange, GetsTheStatusOfItsField)
{
    FrameHeader header;

    EXPECT_EQ(header_status_with_byte(GetParam().offset, GetParam().value, header),
              GetParam().expected);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_WireHeaderRange, ::testing::ValuesIn(K_HEADER_BYTE_ROWS),
                         name_of_header_byte);

/** @brief Tests that a payload of exactly the frame limit passes the header check. */
TEST(Small_WireFormat, APayloadOfExactlyTheFrameLimitIsAccepted)
{
    const Bytes largest = bytes_of({ 0x53, 0x52, 0x44, 0x50, 0x07, 0x00, 0x0B, 0x00, 0x00,
                                     0x00, 0x10, 0x00 });
    FrameHeader header;

    EXPECT_EQ(decode_frame_header(view_of(largest), header), FrameStatus::Ok);
}

/** @brief Tests that a payload one byte over the frame limit is refused. */
TEST(Small_WireFormat, APayloadOneByteOverTheFrameLimitIsTooLong)
{
    const Bytes too_long = bytes_of({ 0x53, 0x52, 0x44, 0x50, 0x07, 0x00, 0x0B, 0x00, 0x01,
                                      0x00, 0x10, 0x00 });
    FrameHeader header;

    EXPECT_EQ(decode_frame_header(view_of(too_long), header), FrameStatus::PayloadTooLong);
}

namespace
{
    /** @brief Holds what a decode of a list count the payload cannot hold left behind. */
    struct ListOutcome
    {
        DecodeResult result;           /**< What the decode returned. */
        std::size_t reserved = 0;      /**< The capacity the list was given before the failure. */
    };

    /** @brief Holds a payload with a list count it cannot hold and the offset of that count. */
    struct ListCountRow
    {
        const char* meaning;      /**< Names the row in a test report. */
        ListOutcome (*decode)();  /**< Builds the payload, decodes it and reports the outcome. */
        std::size_t offset;       /**< The offset of the count that must be refused. */
    };

    /** @brief Names a list count row by its meaning in a test report. */
    std::string name_of_list_count(const ::testing::TestParamInfo<ListCountRow>& info)
    {
        return info.param.meaning;
    }

    /** @brief Holds the offset of the inputs of the golden dispatch, behind its fixed fields. */
    constexpr std::size_t K_DISPATCH_INPUTS_OFFSET = 35;

    const ListCountRow K_LIST_COUNT_ROWS[] = {
        // 0x0CCCCCCD handles of 20 bytes each come to 2^32 + 4 bytes, past a 32-bit product.
        {"DispatchCountPastA32BitProduct",
         [] {
             Bytes dispatch = prefix_of(golden_task_dispatch(), K_DISPATCH_INPUTS_OFFSET);
             const Bytes wrapping_count = bytes_of({ 0xCD, 0xCC, 0xCC, 0x0C });
             const Bytes two_handles(2 * K_BUFFER_HANDLE_BYTES, std::byte{ 0 });
             dispatch.insert(dispatch.end(), wrapping_count.begin(), wrapping_count.end());
             dispatch.insert(dispatch.end(), two_handles.begin(), two_handles.end());
             TaskDispatchMessage message;
             const DecodeResult result = TaskDispatchMessage::decode(view_of(dispatch), message);
             return ListOutcome{ result, message.inputs.capacity() };
         },
         K_DISPATCH_INPUTS_OFFSET},
        {"TaskResultCountOfAThousand",
         [] {
             Bytes payload;
             FieldWriter writer(payload);
             writer.put_u64(99);
             writer.put_enum(TaskResultStatus::Succeeded);
             writer.put_u32(1000);
             TaskResultMessage message;
             const DecodeResult result = TaskResultMessage::decode(view_of(payload), message);
             return ListOutcome{ result, message.outputs.capacity() };
         },
         9},
    };
} // namespace

/** @brief Runs a test once per list count a payload cannot hold. */
class Small_WireListCount : public ::testing::TestWithParam<ListCountRow>
{
};

/** @brief Tests that a list count the payload cannot hold fails before any reserve. */
TEST_P(Small_WireListCount, FailsBeforeAnyReserve)
{
    const ListOutcome outcome = GetParam().decode();

    EXPECT_EQ(outcome.result.status, CodecStatus::OutOfRange);
    EXPECT_EQ(outcome.result.offset, GetParam().offset);
    EXPECT_EQ(outcome.reserved, 0u);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_WireListCount, ::testing::ValuesIn(K_LIST_COUNT_ROWS),
                         name_of_list_count);

/** @brief Tests that a payload with bytes after its last field is refused. */
TEST(Small_WireFormat, RejectsTrailingBytes)
{
    Bytes ping = golden_ping();
    ping.push_back(std::byte{ 0x00 });

    PingMessage message;
    const DecodeResult result = PingMessage::decode(view_of(ping), message);
    EXPECT_EQ(result.status, CodecStatus::TrailingBytes);
    EXPECT_EQ(result.offset, 8u);
}

namespace
{
    /** @brief Holds an encode that must refuse a string above 255 bytes. */
    struct LongStringRow
    {
        const char* meaning;               /**< Names the row in a test report. */
        CodecStatus (*encode)(Bytes& out); /**< Encodes a message that carries the string. */
    };

    /** @brief Names a long string row by its meaning in a test report. */
    std::string name_of_long_string(const ::testing::TestParamInfo<LongStringRow>& info)
    {
        return info.param.meaning;
    }

    /** @brief Holds a string one byte above the limit of 255. */
    const std::string K_LONG_TEXT(256, 'a');

    const LongStringRow K_LONG_STRING_ROWS[] = {
        {"GoodbyeText",
         [](Bytes& out) {
             GoodbyeMessage message;
             message.text = K_LONG_TEXT;
             return append_frame(message, 0, out);
         }},
        {"RejectText",
         [](Bytes& out) {
             RejectMessage message;
             message.text = K_LONG_TEXT;
             return append_frame(message, 0, out);
         }},
    };
} // namespace

/** @brief Runs a test once per message field that carries a string. */
class Small_WireLongString : public ::testing::TestWithParam<LongStringRow>
{
};

/** @brief Tests that a string above 255 bytes does not encode. */
TEST_P(Small_WireLongString, DoesNotEncode)
{
    Bytes out;

    EXPECT_EQ(GetParam().encode(out), CodecStatus::TooLong);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_WireLongString, ::testing::ValuesIn(K_LONG_STRING_ROWS),
                         name_of_long_string);

/** @brief Tests that a frame whose payload does not encode leaves the buffer as it was. */
TEST(Small_WireFormat, AnEncodeRefusalAppendsNoFrame)
{
    GoodbyeMessage message;
    message.text = K_LONG_TEXT;
    Bytes frame = bytes_of({ 0xAA });

    ASSERT_EQ(append_frame(message, 0, frame), CodecStatus::TooLong);

    EXPECT_EQ(frame, bytes_of({ 0xAA }));
}

/** @brief Tests that a string above 255 bytes fails to decode at its length field. */
TEST(Small_WireFormat, AStringAbove255BytesDoesNotDecode)
{
    Bytes payload = bytes_of({ 0x01, 0x00, 0x01 });
    payload.insert(payload.end(), 256, std::byte{ 0x61 });
    GoodbyeMessage decoded;

    const DecodeResult result = GoodbyeMessage::decode(view_of(payload), decoded);

    EXPECT_EQ(result.status, CodecStatus::OutOfRange);
    EXPECT_EQ(result.offset, 1u);
}
