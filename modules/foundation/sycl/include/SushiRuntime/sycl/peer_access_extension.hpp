/**************************************************************************/
/* peer_access_extension.hpp                                              */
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
 * @file peer_access_extension.hpp
 * @brief Declares whether SYCL grants a device access to the memory of its peers.
 * @author Mustafa Garip
 * @see modules/foundation/sycl/README.md
 */

#pragma once

#include <sycl/sycl.hpp>

/**
 * @brief Says whether a device has the oneAPI functions that ask for and grant peer access.
 *
 * DPC++ had the functions before it announced them, so every DPC++ counts.
 */
#if defined(SYCL_EXT_ONEAPI_PEER_ACCESS) || defined(SYCL_IMPLEMENTATION_INTEL)
#define SR_HAS_PEER_ACCESS 1
#else
#define SR_HAS_PEER_ACCESS 0
#endif
