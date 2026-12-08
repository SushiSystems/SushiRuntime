/**************************************************************************/
/* part_kernel_host.hpp                                                   */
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
 * @file part_kernel_host.hpp
 * @brief Declares PartKernelHost, what an engine that runs split nodes takes from the context.
 * @author Mustafa Garip
 * @see modules/engine/execution/README.md
 */

#pragma once

namespace SushiRuntime
{
    class PartKernels;

    namespace Internal::Execution
    {
        /**
         * @brief Takes the part kernels the parts of a split node run through.
         *
         * SchedulerExecutionEngine implements it; an engine that runs no split node does not, and
         * RuntimeContext keeps the installed kernels without handing them on.
         * @see modules/engine/execution/README.md
         */
        class PartKernelHost
        {
            public:
                /** @brief Releases nothing. */
                virtual ~PartKernelHost() = default;

                /**
                 * @brief Hands the engine the part kernels its runs submit parts through.
                 * @param kernels Not owned; null removes the installed ones.
                 * @pre No run is in flight.
                 */
                virtual void install_part_kernels(const PartKernels* kernels) noexcept = 0;

            protected:
                PartKernelHost() = default;
                PartKernelHost(const PartKernelHost&) = default;
                PartKernelHost& operator=(const PartKernelHost&) = default;
                PartKernelHost(PartKernelHost&&) = default;
                PartKernelHost& operator=(PartKernelHost&&) = default;
        };
    } // namespace Internal::Execution
} // namespace SushiRuntime
