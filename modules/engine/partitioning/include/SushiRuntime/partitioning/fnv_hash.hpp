/**************************************************************************/
/* fnv_hash.hpp                                                           */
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
 * @file fnv_hash.hpp
 * @brief Declares FNVHash, the 64-bit FNV-1a accumulator every coherence hash folds into.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/handle/device_key.hpp>
#include <SushiRuntime/machine/part_executor.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /**
         * @brief Accumulates a 64-bit FNV-1a hash over values folded as eight little-endian bytes.
         *
         * The result depends only on the folded values and their order, never on the machine.
         */
        class FNVHash final
        {
            public:
                /** @brief Folds the eight little-endian bytes of value into the hash. */
                constexpr void fold(std::uint64_t value) noexcept
                {
                    for (unsigned shift = 0; shift < 64; shift += 8)
                    {
                        hash_ ^= (value >> shift) & 0xffU;
                        hash_ *= K_PRIME;
                    }
                }

                /** @brief Returns the hash of everything folded so far. */
                [[nodiscard]] constexpr std::uint64_t value() const noexcept
                {
                    return hash_;
                }

            private:
                /// @brief The FNV-1a 64-bit offset basis.
                static constexpr std::uint64_t K_OFFSET = 0xcbf29ce484222325ULL;

                /// @brief The FNV-1a 64-bit prime.
                static constexpr std::uint64_t K_PRIME = 0x100000001b3ULL;

                /// @brief The hash so far.
                std::uint64_t hash_ = K_OFFSET;
        };

        /** @brief Folds every field of key into hash: backend, id kind, each id byte, ordinal. */
        inline void fold_device_key(FNVHash& hash, const DeviceKey& key) noexcept
        {
            hash.fold(static_cast<std::uint64_t>(key.backend));
            hash.fold(static_cast<std::uint64_t>(key.id_kind));
            for (const std::uint8_t byte : key.hardware_id)
                hash.fold(byte);
            hash.fold(key.ordinal);
        }

        /** @brief Holds the word folded before a worker's device, which no backend value equals. */
        constexpr std::uint64_t K_WORKER_DEVICE_MARK = 0xFFFFFFFFFFFFFF01ULL;

        /**
         * @brief Folds executor into hash: a device of this machine as its key alone, a worker's device as
         *        K_WORKER_DEVICE_MARK, the worker and the key, so a plan of this machine hashes as it always did.
         */
        inline void fold_executor(FNVHash& hash, const PlannedExecutor& executor) noexcept
        {
            if (const WorkerDevice* remote = executor.worker())
            {
                hash.fold(K_WORKER_DEVICE_MARK);
                hash.fold(remote->worker);
                fold_device_key(hash, remote->device);
                return;
            }
            fold_device_key(hash, executor.local()->device);
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
