/**************************************************************************/
/* in_memory_kernel_support.hpp                                           */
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
 * @file in_memory_kernel_support.hpp
 * @brief Defines InMemoryKernelSupport, a KernelSupport that answers from a list of device names.
 * @author Mustafa Garip
 * @see modules/platform/topology/README.md
 */

#pragma once

#include <algorithm>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/topology/kernel_support.hpp>

namespace SushiRuntime
{
    namespace Internal::Topology
    {
        /** @brief Runs kernels on every device but those it was given, and keeps what it was asked. */
        class InMemoryKernelSupport final : public KernelSupport
        {
            public:
                /** @param without_kernels The names of the devices the program has no kernel for. */
                explicit InMemoryKernelSupport(std::vector<std::string> without_kernels = {})
                    : without_kernels_(std::move(without_kernels))
                {
                }

                [[nodiscard]] bool runs_kernels(const DeviceDescriptor& device) override
                {
                    asked_.push_back(device.name);
                    return std::find(without_kernels_.begin(), without_kernels_.end(), device.name) ==
                           without_kernels_.end();
                }

                /** @brief Returns the names of the devices asked about, in order. */
                [[nodiscard]] const std::vector<std::string>& asked() const noexcept
                {
                    return asked_;
                }

            private:
                /// @brief The names of the devices without a kernel.
                std::vector<std::string> without_kernels_;
                /// @brief The names asked about so far.
                std::vector<std::string> asked_;
        };
    } // namespace Internal::Topology
} // namespace SushiRuntime
