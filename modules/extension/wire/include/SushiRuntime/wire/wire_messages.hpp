/**************************************************************************/
/* wire_messages.hpp                                                      */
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
 * @file wire_messages.hpp
 * @brief Declares the messages two peers exchange, each with encode and decode.
 * @author Mustafa Garip
 * @see modules/extension/wire/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <string>
#include <string_view>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/core/operation_id.hpp>

#include <SushiRuntime/machine/byte_runs.hpp>

#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/transport/buffer_handle.hpp>
#include <SushiRuntime/transport/message_type.hpp>

#include <SushiRuntime/wire/wire_codec.hpp>

namespace SushiRuntime::Distributed::Wire
{
    /** @brief Holds the encoded size of a BufferHandle: id, version, size. */
    inline constexpr std::size_t K_BUFFER_HANDLE_BYTES = 28;

    /**
     * @brief Names why a peer is refused; the values are frozen for every protocol version.
     */
    enum class RejectReason : std::uint8_t
    {
        Version = 1,    /**< The two sides carry different protocol versions. */
        Authentication, /**< The proof did not verify. */
        Malformed,      /**< A frame did not decode. */
        Busy,           /**< The receiver takes no more peers. */
    };

    /**
     * @brief Names why a peer leaves a session.
     */
    enum class GoodbyeReason : std::uint8_t
    {
        Shutdown = 1, /**< The sender's process is stopping. */
        Liveness,     /**< The sender heard nothing from the receiver for too long. */
        Detach,       /**< The master detached its cluster. */
    };

    /**
     * @brief Names how a dispatched task ended on the worker.
     */
    enum class TaskResultStatus : std::uint8_t
    {
        Succeeded = 1,          /**< The kernel ran and every output chunk was sent. */
        KernelFailed,           /**< The kernel threw. */
        OutputAllocationFailed, /**< The worker could not allocate an output buffer. */
        InputUnavailable,       /**< An input buffer did not arrive. */
        UnknownOperation,       /**< The worker has no kernel for the operation. */
        ShuttingDown,           /**< The worker stopped before the task ran. */
        PartUnsupported,        /**< The worker cannot run a part: no device queue, or no part kernel for it. */
    };

    /**
     * @brief Names what the bytes of a buffer chunk are for.
     */
    enum class ChunkPurpose : std::uint8_t
    {
        PullReply = 1, /**< The master answers a BufferRequest. */
        TaskOutput,    /**< The worker returns bytes a task wrote. */
    };

    /**
     * @brief Names why a buffer transfer stops.
     */
    enum class AbortReason : std::uint8_t
    {
        Stale = 1, /**< The buffer moved past the requested version. */
        Gone,      /**< No task of the worker reads the version, or its bytes cannot be copied. */
    };

    /**
     * @brief Answers a REGISTER: the worker's id and the session's timings.
     */
    struct WelcomeMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Welcome;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, WelcomeMessage& out);

        /** @brief Holds the id the master gave the worker. */
        std::uint32_t worker_id = 0;

        /** @brief Holds the random identifier of the master's session. */
        std::uint64_t session_id = 0;

        /** @brief Holds the silence, in milliseconds, after which a peer counts as lost. */
        std::uint32_t liveness_timeout_ms = 0;

        /** @brief Holds the interval between the master's pings in milliseconds. */
        std::uint32_t ping_interval_ms = 0;

        /** @brief Holds the number of data bytes one buffer chunk carries at most. */
        std::uint32_t chunk_bytes = 0;
    };

    /**
     * @brief Refuses a peer in words.
     *
     * The layout is frozen for every protocol version. A decoded message's text is a view
     * into the payload.
     */
    struct RejectMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Reject;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, RejectMessage& out);

        /** @brief Holds the cause. */
        RejectReason reason = RejectReason::Version;

        /** @brief Holds the protocol version of the side that refuses. */
        std::uint16_t sender_version = 0;

        /** @brief Holds a sentence for the receiver's log, at most 255 bytes. */
        std::string_view text;
    };

    /**
     * @brief Announces that the sender leaves the session.
     *
     * The layout is frozen for every protocol version. A decoded message's text is a view
     * into the payload.
     */
    struct GoodbyeMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Goodbye;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, GoodbyeMessage& out);

        /** @brief Holds the cause. */
        GoodbyeReason reason = GoodbyeReason::Shutdown;

        /** @brief Holds a sentence for the receiver's log, at most 255 bytes. */
        std::string_view text;
    };

    /** @brief Holds the most scalar parameters a dispatch of a whole node carries; decode() refuses more. */
    inline constexpr std::size_t K_MAX_DISPATCH_PARAMETERS = 8;

    /** @brief Holds the most scalar parameters a dispatch of one part carries; decode() refuses more. */
    inline constexpr std::size_t K_MAX_PART_DISPATCH_PARAMETERS = 32;

    /** @brief Holds the longest task name one dispatch carries, in bytes. */
    inline constexpr std::size_t K_MAX_DISPATCH_NAME_BYTES = 63;

    /** @brief Holds the most runs one part may declare for one output; decode() refuses more. */
    inline constexpr std::uint64_t K_MAX_PART_RUNS = std::uint64_t{1} << 20;

    /** @brief Holds the encoded size of one PartOutput. */
    inline constexpr std::size_t K_PART_OUTPUT_BYTES = 36;

    /**
     * @brief Names what one part of a split node writes into one output: the output's place among the kernel's
     *        operands and the bytes the part writes, which are the only bytes it sends back.
     */
    struct PartOutput
    {
        std::uint32_t position = 0; /**< The output's position among the operands the part kernel receives. */
        ByteRuns runs;              /**< The bytes of the output the part writes. */

        /** @brief Returns whether both fields are equal. */
        [[nodiscard]] constexpr bool operator==(const PartOutput& other) const noexcept
        {
            return position == other.position && runs == other.runs;
        }
    };

    /**
     * @brief Returns whether @p runs lie inside @p size_bytes, do not overlap, and number at most K_MAX_PART_RUNS.
     */
    [[nodiscard]] SUSHIRUNTIME_API bool runs_fit(const ByteRuns& runs, std::uint64_t size_bytes) noexcept;

    /**
     * @brief Tells a worker to run one kernel on the named buffers.
     */
    struct TaskDispatchMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::TaskDispatch;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out, reusing the capacity of its lists. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, TaskDispatchMessage& out);

        /** @brief Holds the master's id for the task. */
        std::uint64_t task_id = 0;

        /** @brief Selects the kernel the worker runs. */
        OperationID operation;

        /**
         * @brief Names the task in the worker's log; encode() refuses more than
         *        K_MAX_DISPATCH_NAME_BYTES bytes.
         */
        std::string name;

        /**
         * @brief Holds the scalars the kernel is handed, in order; encode() refuses more than
         *        K_MAX_DISPATCH_PARAMETERS for a whole task and K_MAX_PART_DISPATCH_PARAMETERS for a part.
         */
        std::vector<std::uint64_t> parameters;

        /**
         * @brief Holds the buffers the kernel reads. A part names last the ones it also writes, for
         *        the bytes they hold before it.
         */
        std::vector<BufferHandle> inputs;

        /** @brief Holds the buffers the kernel writes, at the versions its output must carry. */
        std::vector<BufferHandle> outputs;

        /** @brief Holds the index of the worker's device that runs the kernel. */
        std::uint32_t device_index = 0;

        /** @brief Holds the first index of the part's range; with part_last 0 too, the task runs whole. */
        std::uint64_t part_first = 0;

        /** @brief Holds one past the last index of the part's range. */
        std::uint64_t part_last = 0;

        /**
         * @brief Holds, for a part, one entry per output in outputs order; empty for a task that runs whole.
         *
         * The inputs take the operand positions no output names, in order, so the old bytes of a
         * buffer the part also writes stand past the operands of its split.
         */
        std::vector<PartOutput> part_outputs;

        /** @brief Returns whether the task runs whole, through its Kernel, rather than as a part. */
        [[nodiscard]] constexpr bool runs_whole() const noexcept
        {
            return part_first == 0 && part_last == 0;
        }

        /** @brief Returns the most parameters this dispatch may carry: a whole task's cap or a part's. */
        [[nodiscard]] constexpr std::size_t parameter_limit() const noexcept
        {
            return runs_whole() ? K_MAX_DISPATCH_PARAMETERS : K_MAX_PART_DISPATCH_PARAMETERS;
        }
    };

    /**
     * @brief Acknowledges that a dispatch arrived.
     */
    struct TaskAcceptedMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::TaskAccepted;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, TaskAcceptedMessage& out);

        /** @brief Holds the id of the accepted task. */
        std::uint64_t task_id = 0;
    };

    /**
     * @brief Reports how a task ended, after its output bytes travelled as chunks.
     */
    struct TaskResultMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::TaskResult;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out, reusing the capacity of its list. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, TaskResultMessage& out);

        /** @brief Holds the id of the task. */
        std::uint64_t task_id = 0;

        /** @brief Holds how the task ended. */
        TaskResultStatus status = TaskResultStatus::Succeeded;

        /** @brief Holds the buffers the task wrote. */
        std::vector<BufferHandle> outputs;
    };

    /**
     * @brief Asks the master for the bytes of one buffer version.
     */
    struct BufferRequestMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::BufferRequest;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, BufferRequestMessage& out);

        /** @brief Holds the buffer's identifier. */
        GlobalHandle id;

        /** @brief Holds the version the worker needs. */
        std::uint32_t version = 0;
    };

    /**
     * @brief Carries one piece of a buffer's bytes.
     *
     * The data runs from the end of the fixed fields to the end of the payload. A decoded
     * message's data is a view into the payload.
     */
    struct BufferChunkMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::BufferChunk;

        /** @brief Holds the encoded size of the fields in front of the data. */
        static constexpr std::size_t K_PREFIX_BYTES = 45;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, BufferChunkMessage& out);

        /** @brief Holds what the bytes are for. */
        ChunkPurpose purpose = ChunkPurpose::PullReply;

        /** @brief Holds the task the bytes belong to; 0 for a pull reply. */
        std::uint64_t task_id = 0;

        /** @brief Holds the buffer, its version and its whole size. */
        BufferHandle handle;

        /** @brief Holds the position of the data inside the buffer. */
        std::uint64_t offset = 0;

        /** @brief Holds the bytes of this chunk. */
        SushiRuntime::span<const std::byte> data;
    };

    /**
     * @brief Stops the transfer of one buffer version.
     */
    struct BufferAbortMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::BufferAbort;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, BufferAbortMessage& out);

        /** @brief Holds the buffer's identifier. */
        GlobalHandle id;

        /** @brief Holds the version whose transfer stops. */
        std::uint32_t version = 0;

        /** @brief Holds the task the transfer belonged to; 0 for a pull reply. */
        std::uint64_t task_id = 0;

        /** @brief Holds the cause. */
        AbortReason reason = AbortReason::Stale;
    };

    /**
     * @brief Tells a worker to drop a buffer from its cache.
     */
    struct BufferReleaseMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::BufferRelease;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, BufferReleaseMessage& out);

        /** @brief Holds the buffer's identifier. */
        GlobalHandle id;
    };

    /**
     * @brief Probes a worker's round-trip time.
     */
    struct PingMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Ping;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, PingMessage& out);

        /** @brief Holds a value the worker echoes; only the master reads meaning into it. */
        std::uint64_t token = 0;
    };

    /**
     * @brief Answers a PING.
     */
    struct PongMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Pong;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, PongMessage& out);

        /** @brief Holds the token of the PING being answered. */
        std::uint64_t token = 0;

        /** @brief Holds the worker's free device memory in bytes; 0 when unknown. */
        std::uint64_t free_mem = 0;
    };

    /**
     * @brief Reports a worker's load between pings.
     */
    struct HeartbeatMessage
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Heartbeat;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, HeartbeatMessage& out);

        /** @brief Holds the number of tasks waiting on the worker. */
        std::uint32_t queue_depth = 0;

        /** @brief Holds the smallest task id the worker still holds. */
        std::uint64_t oldest_held_task_id = 0;

        /** @brief Holds the bytes the worker's buffer cache uses. */
        std::uint64_t cache_bytes = 0;
    };
} // namespace SushiRuntime::Distributed::Wire
