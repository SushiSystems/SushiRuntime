/**************************************************************************/
/* tamper_order.hpp                                                       */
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
 * @file tamper_order.hpp
 * @brief Declares TamperOrder, by which a test has one frame of a running link spoiled.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>
#include <mutex>
#include <optional>
#include <utility>

namespace SushiRuntime::Distributed::Test
{
    /** @brief Names what happens to the frame that is spoiled. */
    enum class Tampering : std::uint8_t
    {
        Change, /**< One bit of its last byte is turned over. */
        Drop,   /**< It is left out. */
        Repeat, /**< It is sent twice. */
    };

    /** @brief Holds the one order a test gives a running link; any thread may use it. */
    class TamperOrder final
    {
        public:
            /** @brief Has the next sealed frame of the link's direction spoiled. */
            void give(Tampering tampering)
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                order_ = tampering;
            }

            /** @brief Takes the order, so it is carried out once. */
            [[nodiscard]] std::optional<Tampering> take()
            {
                const std::lock_guard<std::mutex> lock(mutex_);
                return std::exchange(order_, std::nullopt);
            }

        private:
            /// @brief Guards order_.
            std::mutex mutex_;

            /// @brief What to do to the next sealed frame, or nothing.
            std::optional<Tampering> order_;
    };
} // namespace SushiRuntime::Distributed::Test
