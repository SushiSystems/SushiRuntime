/**************************************************************************/
/* sycl_kernel_support.hpp                                                */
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
 * @file sycl_kernel_support.hpp
 * @brief Declares SYCLKernelSupport, the KernelSupport over the kernels of the running program.
 * @author Mustafa Garip
 * @see modules/platform/topology/README.md
 */

#pragma once

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/topology/kernel_support.hpp>

namespace SushiRuntime
{
    namespace Internal::Topology
    {
        /**
         * @brief Asks SYCL, and launches an empty kernel where SYCL cannot tell images apart.
         *
         * The device is the one SYCLDeviceEnumerator gave the id of the descriptor.
         */
        class SUSHIRUNTIME_API SYCLKernelSupport final : public KernelSupport
        {
            public:
                [[nodiscard]] bool runs_kernels(const DeviceDescriptor& device) override;
        };
    } // namespace Internal::Topology
} // namespace SushiRuntime
