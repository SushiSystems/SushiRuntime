/**************************************************************************/
/* backend_name.hpp                                                       */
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
 * @file backend_name.hpp
 * @brief Declares the backends as every SYCL toolchain spells them, and what tells them apart.
 * @author Mustafa Garip
 * @see modules/foundation/sycl/README.md
 */

#pragma once

#include <sycl/sycl.hpp>

namespace SushiRuntime
{
    namespace Internal::SYCL
    {
#if defined(SYCL_IMPLEMENTATION_ACPP)
        /** @brief Names the OpenCL backend. */
        inline constexpr sycl::backend K_OPENCL_BACKEND = sycl::backend::ocl;

        /** @brief Names the Level Zero backend. */
        inline constexpr sycl::backend K_LEVEL_ZERO_BACKEND = sycl::backend::level_zero;

        /** @brief Names the CUDA backend. */
        inline constexpr sycl::backend K_CUDA_BACKEND = sycl::backend::cuda;

        /** @brief Names the HIP backend. */
        inline constexpr sycl::backend K_HIP_BACKEND = sycl::backend::hip;

        /** @brief Returns whether a backend runs kernels on the CPU with no driver below it. */
        [[nodiscard]] constexpr bool is_host_backend(sycl::backend backend) noexcept
        {
            return backend == sycl::backend::omp;
        }
#else
        /** @brief Names the OpenCL backend. */
        inline constexpr sycl::backend K_OPENCL_BACKEND = sycl::backend::opencl;

        /** @brief Names the Level Zero backend. */
        inline constexpr sycl::backend K_LEVEL_ZERO_BACKEND = sycl::backend::ext_oneapi_level_zero;

        /** @brief Names the CUDA backend. */
        inline constexpr sycl::backend K_CUDA_BACKEND = sycl::backend::ext_oneapi_cuda;

        /** @brief Names the HIP backend. */
        inline constexpr sycl::backend K_HIP_BACKEND = sycl::backend::ext_oneapi_hip;

        /** @brief Returns whether a backend runs kernels on the CPU with no driver below it. */
        [[nodiscard]] constexpr bool is_host_backend([[maybe_unused]] sycl::backend backend) noexcept
        {
#if defined(SYCL_IMPLEMENTATION_SUSHISYCL)
            return backend == sycl::backend::ext_sushisycl_host;
#else
            return false;
#endif
        }
#endif

        /** @brief Returns the text name of a backend, "other" for one the library does not know. */
        [[nodiscard]] constexpr const char* backend_name(sycl::backend backend) noexcept
        {
            switch (backend)
            {
                case K_OPENCL_BACKEND:
                    return "opencl";
                case K_LEVEL_ZERO_BACKEND:
                    return "level_zero";
                case K_CUDA_BACKEND:
                    return "cuda";
                case K_HIP_BACKEND:
                    return "hip";
                default:
                    return "other";
            }
        }
    } // namespace Internal::SYCL
} // namespace SushiRuntime
