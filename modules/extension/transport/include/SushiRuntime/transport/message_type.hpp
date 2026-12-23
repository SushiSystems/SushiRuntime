/**************************************************************************/
/* message_type.hpp                                                       */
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
 * @file message_type.hpp
 * @brief Declares MessageType, the type byte of a distributed frame.
 * @author Mustafa Garip
 * @see modules/extension/transport/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace SushiRuntime::Distributed
{
    /**
     * @brief Names the messages of the protocol by their type byte.
     */
    enum class MessageType : std::uint8_t
    {
        Hello = 1,     /**< Worker to master: the worker's public key. */
        Challenge,     /**< Master to worker: the master's public key and proof. */
        Proof,         /**< Worker to master: the worker's proof. */
        Welcome,       /**< Master to worker: worker id and the session's timings. */
        Reject,        /**< Either way: the receiver is refused, with the cause. */
        Goodbye,       /**< Either way: the sender is leaving, with the cause. */
        TaskDispatch,  /**< Master to worker: run this kernel on these buffers. */
        TaskAccepted,  /**< Worker to master: the dispatch arrived. */
        TaskResult,    /**< Worker to master: the task ended, with its status. */
        BufferRequest, /**< Worker to master: send the bytes of this buffer version. */
        BufferChunk,   /**< Either way: one piece of a buffer's bytes. */
        BufferAbort,   /**< Sender to receiver: the transfer of this buffer stops. */
        BufferRelease, /**< Master to worker: drop this buffer from the cache. */
        Ping,          /**< Master to worker: round-trip probe carrying a token. */
        Pong,          /**< Worker to master: the token back, with free memory. */
        Heartbeat,     /**< Worker to master: queue depth, oldest task and cache size. */
        Register,      /**< Worker to master: name, devices, kernels and capacity. */
    };

    /** @brief Holds the smallest type byte a frame may carry. */
    inline constexpr std::uint8_t K_FIRST_MESSAGE_TYPE = 1;

    /** @brief Holds the largest type byte a frame may carry. */
    inline constexpr std::uint8_t K_LAST_MESSAGE_TYPE = 17;

    /** @brief Holds the number of message types. */
    inline constexpr std::size_t K_MESSAGE_TYPE_COUNT = 17;

    /** @brief Returns whether a byte read from a frame names a message type. */
    [[nodiscard]] constexpr bool is_message_type(std::uint8_t value) noexcept
    {
        return value >= K_FIRST_MESSAGE_TYPE && value <= K_LAST_MESSAGE_TYPE;
    }

    /**
     * @brief Returns the upper-case name of a message type for a log line.
     * @return "UNKNOWN" for a value outside the enumeration.
     */
    [[nodiscard]] constexpr const char* message_type_name(MessageType type) noexcept
    {
        constexpr const char* K_NAMES[K_MESSAGE_TYPE_COUNT + 1] = {
            "UNKNOWN",        "HELLO",          "CHALLENGE",     "PROOF",       "WELCOME",
            "REJECT",         "GOODBYE",        "TASK_DISPATCH", "TASK_ACCEPTED",
            "TASK_RESULT",    "BUFFER_REQUEST", "BUFFER_CHUNK",  "BUFFER_ABORT",
            "BUFFER_RELEASE", "PING",           "PONG",          "HEARTBEAT",   "REGISTER",
        };
        const std::uint8_t value = static_cast<std::uint8_t>(type);
        return K_NAMES[is_message_type(value) ? value : 0];
    }

    /**
     * @brief Holds the private codec of the protocol; these names reach it unqualified.
     */
    namespace Wire
    {
        using Distributed::is_message_type;
        using Distributed::K_FIRST_MESSAGE_TYPE;
        using Distributed::K_LAST_MESSAGE_TYPE;
        using Distributed::K_MESSAGE_TYPE_COUNT;
        using Distributed::message_type_name;
        using Distributed::MessageType;
    } // namespace Wire
} // namespace SushiRuntime::Distributed
