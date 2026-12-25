/**************************************************************************/
/* version.hpp                                                            */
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
 * @file version.hpp
 * @brief Declares the library's version macros, runtime_version() and the version check.
 * @author Mustafa Garip
 * @see modules/foundation/core/README.md
 */

#pragma once

#include <string>

#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/export.hpp>

/** @brief Expands to the major version of the headers being compiled against. */
#define SUSHIRUNTIME_VERSION_MAJOR 0
/** @brief Expands to the minor version of the headers being compiled against. */
#define SUSHIRUNTIME_VERSION_MINOR 11
/** @brief Expands to the patch version of the headers being compiled against. */
#define SUSHIRUNTIME_VERSION_PATCH 0

/** @brief Expands to the dotted version of the headers being compiled against, as a literal. */
#define SUSHIRUNTIME_VERSION_STRING "0.11.0"

/**
 * @brief Encodes a major, minor and patch version as one integer.
 * @pre minor and patch are each below 100.
 */
#define SUSHIRUNTIME_VERSION_ENCODE(major, minor, patch) \
    ((major) * 10000 + (minor) * 100 + (patch))

/**
 * @brief Expands to the header version as one integer, encoded by SUSHIRUNTIME_VERSION_ENCODE.
 */
#define SUSHIRUNTIME_VERSION                                     \
    SUSHIRUNTIME_VERSION_ENCODE(SUSHIRUNTIME_VERSION_MAJOR,      \
                                SUSHIRUNTIME_VERSION_MINOR,      \
                                SUSHIRUNTIME_VERSION_PATCH)

namespace SushiRuntime
{
    /**
     * @brief Holds a library version, split into its three components.
     */
    struct Version
    {
        int major = 0;  /**< Incompatible API changes. */
        int minor = 0;  /**< Backward-compatible additions. */
        int patch = 0;  /**< Backward-compatible fixes. */
    };

    /**
     * @brief Returns the version the loaded library was built from.
     * @see modules/foundation/core/README.md
     */
    [[nodiscard]] SUSHIRUNTIME_API Version runtime_version() noexcept;

    /**
     * @brief The version the loaded library was built from, dotted.
     * @return A null-terminated literal owned by the library; never null.
     */
    [[nodiscard]] SUSHIRUNTIME_API const char* runtime_version_string() noexcept;

    /**
     * @brief Returns whether two versions agree by major and minor.
     * @param headers The version the caller's headers declare.
     * @param loaded  The version the loaded library reports.
     * @see modules/foundation/core/README.md
     */
    [[nodiscard]] inline bool version_matches(const Version& headers,
                                              const Version& loaded) noexcept
    {
        return loaded.major == headers.major && loaded.minor == headers.minor;
    }

    /**
     * @brief Returns whether the loaded library matches these headers, by major and minor.
     * @see modules/foundation/core/README.md
     */
    [[nodiscard]] inline bool version_matches() noexcept
    {
        return version_matches(Version{SUSHIRUNTIME_VERSION_MAJOR, SUSHIRUNTIME_VERSION_MINOR,
                                       SUSHIRUNTIME_VERSION_PATCH},
                               runtime_version());
    }

    namespace Detail
    {
        /** @brief Returns @p version as "major.minor.patch". */
        [[nodiscard]] inline std::string dotted(const Version& version)
        {
            return std::to_string(version.major) + "." + std::to_string(version.minor) + "." +
                   std::to_string(version.patch);
        }

        /**
         * @brief Stops the process unless two versions agree by major and minor.
         * @param headers The version the caller's headers declare.
         * @param loaded  The version the loaded library reports.
         * @pre headers and loaded have one major and one minor number.
         */
        inline void require_same_release(const Version& headers, const Version& loaded)
        {
            const bool library_is_older =
                loaded.major < headers.major ||
                (loaded.major == headers.major && loaded.minor < headers.minor);
            SR_VERIFY(headers.major == loaded.major && headers.minor == loaded.minor,
                      ("SushiRuntime headers are " + dotted(headers) +
                       " and the loaded library is " + dotted(loaded) + "; " +
                       (library_is_older ? "an older" : "a newer") +
                       " sushiruntime shared library is earlier on the loader path.")
                          .c_str());
        }
    } // namespace Detail

    /**
     * @brief Stops the process unless the loaded library matches these headers, by major and
     *        minor.
     * @pre version_matches() is true.
     * @see modules/foundation/core/README.md
     */
    inline void require_matching_version()
    {
        Detail::require_same_release(Version{SUSHIRUNTIME_VERSION_MAJOR,
                                             SUSHIRUNTIME_VERSION_MINOR,
                                             SUSHIRUNTIME_VERSION_PATCH},
                                     runtime_version());
    }

} // namespace SushiRuntime
