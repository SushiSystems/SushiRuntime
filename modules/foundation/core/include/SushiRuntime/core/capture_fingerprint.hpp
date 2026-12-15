/**************************************************************************/
/* capture_fingerprint.hpp                                                */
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
 * @file capture_fingerprint.hpp
 * @brief Declares CaptureFingerprint, the bytes a recorded kernel submission was built from.
 * @author Mustafa Garip
 * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
 */

#pragma once

#include <array>
#include <cstddef>
#include <cstdint>
#include <cstring>
#include <type_traits>

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief Stands for one type in a fingerprint; its address differs from every other type's. */
        template <class Identity>
        inline constexpr char K_CAPTURE_TYPE_TAG = 0;

        /**
         * @brief Holds the type and the bytes a kernel's command group submits, so two recordings
         *        whose fingerprints are equal submit equal work.
         *
         * A fingerprint whose bytes are unknown equals no fingerprint, itself included; its type
         * still tells whether two submissions run the same kernel.
         * @see docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md
         */
        class CaptureFingerprint final
        {
            public:
                /** @brief Bytes the parts of one capture may take; a larger capture is not fingerprinted. */
                static constexpr std::size_t K_MAX_CAPTURE_BYTES = 256;

                /** @brief Bytes of bound pointers a fingerprint may add after its capture. */
                static constexpr std::size_t K_MAX_POINTER_BYTES = 64;

                /** @brief Builds a fingerprint that knows neither a type nor bytes. */
                CaptureFingerprint() noexcept = default;

                /**
                 * @brief Returns the fingerprint of @p parts, captured by a command group of type
                 *        @p Identity; its bytes are unknown when a part is not trivially copyable or
                 *        the parts exceed K_MAX_CAPTURE_BYTES.
                 * @tparam Identity A type that fixes the kernel the command group submits, such as
                 *         the command group's own.
                 */
                template <class Identity, class... Parts>
                [[nodiscard]] static CaptureFingerprint of(const Parts&... parts) noexcept
                {
                    CaptureFingerprint fingerprint;
                    fingerprint.type_ = &K_CAPTURE_TYPE_TAG<Identity>;
                    if constexpr ((std::is_trivially_copyable_v<Parts> && ...) &&
                                  (sizeof(Parts) + ... + 0) <= K_MAX_CAPTURE_BYTES)
                    {
                        (fingerprint.append(&parts, sizeof(Parts)), ...);
                        fingerprint.known_ = true;
                    }
                    return fingerprint;
                }

                /** @brief Returns whether the fingerprint knows the bytes of its capture. */
                [[nodiscard]] bool is_known() const noexcept
                {
                    return known_;
                }

                /**
                 * @brief Returns whether both fingerprints name one type, so their command groups
                 *        submit the same kernel, whatever their bytes.
                 */
                [[nodiscard]] bool has_same_kernel(const CaptureFingerprint& other) const noexcept
                {
                    return type_ != nullptr && type_ == other.type_;
                }

                /**
                 * @brief Adds one pointer a dispatch bound for the kernel; the fingerprint knows
                 *        nothing afterwards when the pointers no longer fit.
                 */
                void add_pointer(const void* pointer) noexcept
                {
                    if (!known_ || pointer_bytes_ + sizeof(pointer) > K_MAX_POINTER_BYTES)
                    {
                        known_ = false;
                        return;
                    }
                    append(&pointer, sizeof(pointer));
                    pointer_bytes_ = static_cast<std::uint8_t>(pointer_bytes_ + sizeof(pointer));
                }

                /** @brief Returns whether both know their bytes and the type and bytes are equal. */
                [[nodiscard]] friend bool operator==(const CaptureFingerprint& left,
                                                     const CaptureFingerprint& right) noexcept
                {
                    return left.known_ && right.known_ && left.type_ == right.type_ &&
                           left.size_ == right.size_ &&
                           std::memcmp(left.bytes_.data(), right.bytes_.data(), left.size_) == 0;
                }

                /** @brief Returns the negation of operator==. */
                [[nodiscard]] friend bool operator!=(const CaptureFingerprint& left,
                                                     const CaptureFingerprint& right) noexcept
                {
                    return !(left == right);
                }

            private:
                /** @brief Copies @p size bytes from @p source after the bytes held. */
                void append(const void* source, std::size_t size) noexcept
                {
                    std::memcpy(bytes_.data() + size_, source, size);
                    size_ = static_cast<std::uint16_t>(size_ + size);
                }

                std::array<unsigned char, K_MAX_CAPTURE_BYTES + K_MAX_POINTER_BYTES> bytes_{}; /**< The capture, then the bound pointers. */
                const void* type_ = nullptr; /**< K_CAPTURE_TYPE_TAG of the submitting type, or null. */
                std::uint16_t size_ = 0;     /**< Bytes of bytes_ in use. */
                std::uint8_t pointer_bytes_ = 0; /**< Bytes of bytes_ the added pointers take. */
                bool known_ = false;         /**< Whether every byte of the capture is held. */
        };

    } // namespace Detail
} // namespace SushiRuntime
