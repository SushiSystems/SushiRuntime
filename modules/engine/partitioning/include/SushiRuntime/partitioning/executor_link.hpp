/**************************************************************************/
/* executor_link.hpp                                                      */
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
 * @file executor_link.hpp
 * @brief Declares ExecutorLink, the transfer model of the link that reaches an executor, and MeasuredLink.
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/core/export.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        /** @brief Prices the bytes that cross the link between this machine and the machine of an executor. */
        class SUSHIRUNTIME_API ExecutorLink
        {
            public:
                /** @brief Destroys the link through the pointer an executor holds. */
                virtual ~ExecutorLink() = default;

                /** @brief Returns the seconds bytes take to cross the link; zero for no bytes. */
                [[nodiscard]] virtual double transfer_seconds(std::uint64_t bytes) const = 0;
        };

        /** @brief Prices a transfer as the link's latency plus the bytes over its bandwidth, both measured. */
        class SUSHIRUNTIME_API MeasuredLink final : public ExecutorLink
        {
            public:
                /**
                 * @brief Builds the link of a measured latency and bandwidth.
                 * @param latency_seconds Seconds before the first byte arrives; finite and not negative.
                 * @param bytes_per_second Bytes a second once they flow; zero or less prices every transfer as infinite.
                 */
                MeasuredLink(double latency_seconds, double bytes_per_second) noexcept;

                [[nodiscard]] double transfer_seconds(std::uint64_t bytes) const override;

            private:
                /// @brief Seconds before the first byte arrives.
                double latency_seconds_;

                /// @brief Bytes a second once they flow.
                double bytes_per_second_;
        };
    } // namespace Internal::Coherence
} // namespace SushiRuntime
