/**************************************************************************/
/* compile_external_memory_extension.cpp                                  */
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
 * @file compile_external_memory_extension.cpp
 * @brief Compiles external_memory_extension.hpp on its own and holds which SYCL has the import.
 * @see tests/foundation/sycl/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/sycl/external_memory_extension.hpp>

#if defined(SYCL_IMPLEMENTATION_INTEL) || defined(SYCL_IMPLEMENTATION_SUSHISYCL)
static_assert(SR_HAS_EXTERNAL_MEMORY == 1, "DPC++ and SushiSYCL import external memory");
#endif

#if SR_HAS_EXTERNAL_MEMORY
/// @brief Names the handle kinds a caller of the import tells apart.
using HandleKind = SushiRuntime::Internal::SYCL::ExternalMemoryExtension::external_mem_handle_type;
static_assert(HandleKind::win32_nt_handle != HandleKind::opaque_fd);
#endif
