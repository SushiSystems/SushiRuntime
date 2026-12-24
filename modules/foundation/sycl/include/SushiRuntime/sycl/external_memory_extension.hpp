/**************************************************************************/
/* external_memory_extension.hpp                                          */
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
 * @file external_memory_extension.hpp
 * @brief Declares the SYCL extension that imports memory of another API, where SYCL has it.
 * @author Mustafa Garip
 * @see modules/foundation/sycl/README.md
 */

#pragma once

#include <sycl/sycl.hpp>

/**
 * @brief Says whether SYCL imports external memory with the oneAPI names.
 *
 * DPC++ states it with its bindless images, and SushiSYCL, which has no images, with a macro of
 * its own.
 */
#if defined(SYCL_EXT_ONEAPI_BINDLESS_IMAGES) || defined(SUSHISYCL_EXT_EXTERNAL_MEMORY)
#define SR_HAS_EXTERNAL_MEMORY 1
#include <sycl/ext/oneapi/bindless_images.hpp>
#else
#define SR_HAS_EXTERNAL_MEMORY 0
#endif

#if SR_HAS_EXTERNAL_MEMORY
namespace SushiRuntime
{
    namespace Internal::SYCL
    {
        /** @brief Names the oneAPI extension that imports external memory. */
        namespace ExternalMemoryExtension = sycl::ext::oneapi::experimental;
    } // namespace Internal::SYCL
} // namespace SushiRuntime
#endif
