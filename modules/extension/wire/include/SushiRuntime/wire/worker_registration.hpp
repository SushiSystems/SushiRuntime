/**************************************************************************/
/* worker_registration.hpp                                                */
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
 * @file worker_registration.hpp
 * @brief Declares WorkerRegistration, the REGISTER message: what a worker says of itself.
 * @author Mustafa Garip
 * @see modules/extension/wire/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <optional>
#include <string>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/transport/message_type.hpp>

#include <SushiRuntime/wire/wire_codec.hpp>
#include <SushiRuntime/wire/worker_device_profile.hpp>

namespace SushiRuntime::Distributed::Wire
{
    /** @brief Holds what a worker says of itself when it joins; it owns every text. */
    struct WorkerRegistration
    {
        /** @brief Holds the type byte of this message. */
        static constexpr MessageType K_TYPE = MessageType::Register;

        /** @brief Appends the payload to out. */
        [[nodiscard]] SUSHIRUNTIME_API CodecStatus encode(std::vector<std::byte>& out) const;

        /** @brief Reads a payload into out; every device gets a profile, which may be empty. */
        [[nodiscard]] SUSHIRUNTIME_API static DecodeResult
        decode(SushiRuntime::span<const std::byte> payload, WorkerRegistration& out);

        /** @brief Names the build of the worker. */
        std::string build_id;

        /** @brief Holds its name, operating system, labels and devices. */
        NodeFacts facts;

        /** @brief Holds the static profile of facts.devices[i] at i; one past its end has none. */
        std::vector<WorkerDeviceProfile> profiles;

        /** @brief Holds the operations it has a kernel for. */
        std::vector<OperationID> operations;

        /** @brief Counts the tasks and parts it takes at a time. */
        std::uint32_t max_jobs = 0;

        /** @brief Counts the bytes its buffer cache may hold. */
        std::uint64_t cache_budget = 0;
    };

    /**
     * @brief Names the first text a REGISTER cannot carry: one above K_MAX_STRING_BYTES.
     * @return Nothing when every text fits; otherwise the field, its size and the limit.
     */
    [[nodiscard]] SUSHIRUNTIME_API std::optional<std::string>
    unsendable_fact(const WorkerRegistration& registration);
} // namespace SushiRuntime::Distributed::Wire
