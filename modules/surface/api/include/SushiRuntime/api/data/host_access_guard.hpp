/**************************************************************************/
/* host_access_guard.hpp                                                  */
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
 * @file host_access_guard.hpp
 * @brief Declares the check a debug build makes on a host access, and its call site.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/data/README.md
 */

#pragma once

#include <cstddef>
#include <type_traits>
#include <utility>

#include <SushiRuntime/context/context_handle.hpp>
#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/handle/global_handle.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        /** @brief Names a line of the caller's source. */
        struct CallSite
        {
            const char* file = ""; /**< The file, as the compiler spells it; a string literal. */
            int line = 0;          /**< The line. */

            /** @brief Returns the calling line, or that of the call it is a default argument in. */
            [[nodiscard]] static constexpr CallSite current(const char* file = __builtin_FILE(),
                                                            int line = __builtin_LINE()) noexcept
            {
                return CallSite{file, line};
            }
        };

        /** @brief Describes the elements one accessor hands the host. */
        struct HostAccess
        {
            const char* call = "";            /**< The accessor, as a message names it. */
            GlobalHandle buffer;              /**< The buffer. */
            const void* address = nullptr;    /**< Its first element; null for a planned buffer. */
            std::size_t first = 0;            /**< First element handed out. */
            std::size_t count = 0;            /**< Elements handed out; 0 touches nothing. */
            const void* state_view = nullptr; /**< View of the State it is a field of, or null. */
        };

        /**
         * @brief Logs an ERROR when a run in flight writes the buffer a host access touches, once
         *        per run and call site.
         *
         * A library built with NDEBUG lists no run, so there it logs nothing.
         * @see modules/surface/api/include/SushiRuntime/api/data/README.md
         */
        SUSHIRUNTIME_API void report_access_during_run(const ContextHandle& context,
                                                       const HostAccess& access,
                                                       CallSite site) noexcept;

        /** @brief Holds an element index and the line that wrote it. */
        class LocatedIndex final
        {
            public:
                /** @brief Takes an index of any arithmetic type. */
                constexpr LocatedIndex(std::size_t index,
                                       CallSite at = CallSite::current()) noexcept
                    : site(at), index_(index)
                {

                }

                /** @brief Takes an index of a class type that converts to std::size_t. */
                template <class Index,
                          std::enable_if_t<
                              std::is_class<std::remove_reference_t<Index>>::value &&
                                  !std::is_same<std::decay_t<Index>, LocatedIndex>::value &&
                                  std::is_convertible<Index, std::size_t>::value,
                              int> = 0>
                constexpr LocatedIndex(Index&& index, CallSite at = CallSite::current())
                    : site(at), index_(std::forward<Index>(index))
                {

                }

                /** @brief Returns the index. */
                constexpr operator std::size_t() const noexcept { return index_; }

                /** @brief The line that wrote the index. */
                CallSite site;

            private:
                /** @brief The index. */
                std::size_t index_;
        };

#if SR_ENABLE_ASSERTIONS
        /** @brief Names the parameter of operator[]: a std::size_t that knows its call site. */
        using HostIndex = LocatedIndex;
#else
        /** @brief Names the parameter of operator[]: a plain std::size_t. */
        using HostIndex = std::size_t;
#endif
    } // namespace Detail
} // namespace SushiRuntime

/**
 * @def SR_CALL_SITE_PARAMETER
 * @brief Declares the defaulted call site of an accessor with no other parameter; empty where
 *        SR_ENABLE_ASSERTIONS is 0.
 *
 * SR_LAST_CALL_SITE_PARAMETER declares it after other parameters, and SR_GUARD_HOST_ACCESS runs a
 * guard_host_access() call only where the parameter exists.
 */
#if SR_ENABLE_ASSERTIONS
#    define SR_CALL_SITE_PARAMETER \
        ::SushiRuntime::Detail::CallSite site = ::SushiRuntime::Detail::CallSite::current()
#    define SR_LAST_CALL_SITE_PARAMETER , SR_CALL_SITE_PARAMETER
#    define SR_GUARD_HOST_ACCESS(guard_call) guard_call
#else
#    define SR_CALL_SITE_PARAMETER
#    define SR_LAST_CALL_SITE_PARAMETER
#    define SR_GUARD_HOST_ACCESS(guard_call) static_cast<void>(0)
#endif
