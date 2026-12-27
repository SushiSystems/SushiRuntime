/**************************************************************************/
/* kernel_id_extension.hpp                                                */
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
 * @file kernel_id_extension.hpp
 * @brief Declares whether SYCL tells which kernels a program holds and which devices they fit.
 * @author Mustafa Garip
 * @see modules/foundation/sycl/README.md
 */

#pragma once

#include <sycl/sycl.hpp>

/** @brief Says whether SYCL has get_kernel_ids(), get_kernel_id() and is_compatible(). */
#if defined(SYCL_IMPLEMENTATION_INTEL) || defined(SYCL_IMPLEMENTATION_SUSHISYCL)
#define SR_HAS_KERNEL_IDS 1
#else
#define SR_HAS_KERNEL_IDS 0
#endif
