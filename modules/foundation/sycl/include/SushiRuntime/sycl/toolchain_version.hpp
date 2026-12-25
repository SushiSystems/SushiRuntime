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
 * @brief Declares ToolchainVersion, which names the SYCL toolchain a unit is compiled with.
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
        /** @brief Holds what a SYCL toolchain states about itself. */
        struct ToolchainVersion
        {
            std::string name;     /**< The implementation, or "unknown". */
            std::string version;  /**< Its version, empty where it states none. */
            std::string compiler; /**< The date of its compiler, empty where it states none. */
        };

        /** @brief Returns what the toolchain that compiles the including unit states about itself. */
        [[nodiscard]] inline ToolchainVersion toolchain_version()
        {
#if defined(__SYCL_COMPILER_VERSION)
            return {"DPC++ libsycl",
                    std::to_string(__LIBSYCL_MAJOR_VERSION) + "." +
                        std::to_string(__LIBSYCL_MINOR_VERSION) + "." +
                        std::to_string(__LIBSYCL_PATCH_VERSION),
                    std::to_string(__SYCL_COMPILER_VERSION)};
#elif defined(SYCL_IMPLEMENTATION_SUSHISYCL)
            return {"SushiSYCL",
                    std::to_string(SUSHISYCL_VERSION_MAJOR) + "." +
                        std::to_string(SUSHISYCL_VERSION_MINOR) + "." +
                        std::to_string(SUSHISYCL_VERSION_PATCH),
                    ""};
#elif defined(ACPP_VERSION_MAJOR)
            return {"AdaptiveCpp",
                    std::to_string(ACPP_VERSION_MAJOR) + "." + std::to_string(ACPP_VERSION_MINOR) +
                        "." + std::to_string(ACPP_VERSION_PATCH),
                    ""};
#else
            return {"unknown", "", ""};
#endif
        }

        /** @brief Returns everything a toolchain states, as one text. */
        [[nodiscard]] inline std::string full_text(const ToolchainVersion& toolchain)
        {
            std::string text = toolchain.name;
            if (!toolchain.version.empty())
                text += " " + toolchain.version;
            if (!toolchain.compiler.empty())
                text += " compiler " + toolchain.compiler;
            return text;
        }

        /**
         * @brief Returns the text a profile records: the date of the compiler, or the whole text
         *        of a toolchain that states no date.
         */
        [[nodiscard]] inline std::string recorded_text(const ToolchainVersion& toolchain)
        {
            return toolchain.compiler.empty() ? full_text(toolchain) : toolchain.compiler;
        }
    } // namespace Internal::SYCL
} // namespace SushiRuntime
