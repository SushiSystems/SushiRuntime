/**************************************************************************/
/* in_process_fabric.hpp                                                  */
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
 * @file in_process_fabric.hpp
 * @brief Declares InProcessFabric, the in-memory network of a test, and the faults it injects.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/transport/message_type.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Names what the fabric does with one frame in flight.
         */
        enum class FaultAction : std::uint8_t
        {
            Deliver,   /**< Pass the frame to its destination. */
            Drop,      /**< Discard it, as a lost packet. */
            Duplicate, /**< Deliver it twice, as a repeated transmission. */
            Hold,      /**< Park it until flush_held(), as an arbitrarily slow link. */
        };

        /**
         * @brief Names the way a frame travels on the fabric.
         */
        enum class FrameDirection : std::uint8_t
        {
            MasterToWorker, /**< Sent by the master endpoint. */
            WorkerToMaster, /**< Sent by a worker endpoint. */
        };

        /**
         * @brief Describes one frame to a fault policy.
         */
        struct FaultedFrame
        {
            /** @brief Holds the way the frame travels. */
            FrameDirection direction = FrameDirection::MasterToWorker;

            /** @brief Holds the index of the worker endpoint that sends or receives it. */
            std::size_t worker_index = 0;

            /** @brief Holds the frame's type. */
            MessageType type = MessageType::Hello;

            /** @brief Holds the frame's flag byte. */
            std::uint8_t flags = 0;

            /** @brief Holds the payload; valid during the policy call only. */
            SushiRuntime::span<const std::byte> payload;
        };

        /**
         * @brief Decides the fate of each frame, control or stream, as it enters the fabric.
         *
         * Called on the thread that moves the frame, several at once, with no fabric lock
         * held. It does not call the fabric or an endpoint.
         */
        using FaultPolicy = std::function<FaultAction(const FaultedFrame& frame)>;

        /**
         * @brief Joins one master endpoint and any number of worker endpoints in one process.
         *
         * The endpoints share the fabric's state, so the fabric and its endpoints may be
         * destroyed in any order. Every member may be called from any thread.
         * @see modules/extension/in_process_transport/README.md
         */
        class SUSHIRUNTIME_API InProcessFabric final
        {
            public:
                /** @brief Builds a fabric with no endpoint, no fault policy and no partition. */
                InProcessFabric();

                /** @brief Releases the fabric's share of the state. */
                ~InProcessFabric();

                InProcessFabric(const InProcessFabric&) = delete;
                InProcessFabric& operator=(const InProcessFabric&) = delete;
                InProcessFabric(InProcessFabric&&) = delete;
                InProcessFabric& operator=(InProcessFabric&&) = delete;

                /** @brief Returns the number of worker endpoints made on this fabric. */
                [[nodiscard]] std::size_t worker_count() const;

                /**
                 * @brief Sets the policy every later frame is put to; an empty one delivers all.
                 */
                void set_fault_policy(FaultPolicy policy);

                /**
                 * @brief Delivers every held frame.
                 * @param shuffle_seed Seed of the delivery order; 0 keeps the order of arrival.
                 */
                void flush_held(std::uint64_t shuffle_seed = 0);

                /**
                 * @brief Asks the drive of every endpoint for a pump round.
                 *
                 * A test calls it after advancing an ExecutorDrive's clock, so a due connection
                 * attempt runs.
                 */
                void wake_all();

                /** @brief Returns the number of frames the policy has parked. */
                [[nodiscard]] std::size_t held_count() const;

                /**
                 * @brief Cuts or restores the link of one worker endpoint.
                 *
                 * While cut, frames to and from the worker are discarded and neither side is
                 * told, as on a half-open link; the connection stays open.
                 * @param worker_index Index in the order the worker endpoints were made.
                 */
                void set_partitioned(std::size_t worker_index, bool partitioned);

            private:
                friend class InProcessTransport;

                struct Impl;

                /** @brief Holds the endpoints and the faults of their links. */
                std::shared_ptr<Impl> impl_;
        };
    } // namespace Distributed
} // namespace SushiRuntime
