/**************************************************************************/
/* toolchain_version.hpp                                                  */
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
 * @file toolchain_version.hpp
 * @brief Declares the text that names the SYCL toolchain a unit is compiled with.
 * @author Mustafa Garip
 * @see modules/foundation/sycl/README.md
 */

#pragma once

#include <string>

#include <sycl/sycl.hpp>

namespace SushiRuntime
{
    namespace Internal::SYCL
    {
        /**
         * @brief Returns the version of DPC++, or the name and version of another toolchain;
         *        "unknown" for one that states neither.
         */
        [[nodiscard]] inline std::string toolchain_version()
        {
#if defined(__SYCL_COMPILER_VERSION)
            return std::to_string(__SYCL_COMPILER_VERSION);
#elif defined(SYCL_IMPLEMENTATION_SUSHISYCL)
            return "sushisycl " + std::to_string(SUSHISYCL_VERSION_MAJOR) + "." +
                   std::to_string(SUSHISYCL_VERSION_MINOR) + "." +
                   std::to_string(SUSHISYCL_VERSION_PATCH);
#elif defined(ACPP_VERSION_MAJOR)
            return "adaptivecpp " + std::to_string(ACPP_VERSION_MAJOR) + "." +
                   std::to_string(ACPP_VERSION_MINOR) + "." + std::to_string(ACPP_VERSION_PATCH);
#else
            return "unknown";
#endif
        }
    } // namespace Internal::SYCL
} // namespace SushiRuntime
