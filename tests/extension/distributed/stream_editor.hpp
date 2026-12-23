/**************************************************************************/
/* stream_editor.hpp                                                      */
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
 * @file stream_editor.hpp
 * @brief Declares StreamEditor, which changes the bytes of a proxied link on their way.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <vector>

#include <SushiRuntime/core/span.hpp>

namespace SushiRuntime::Distributed::Test
{
    /** @brief Changes the bytes of one direction of one connection; one thread calls it. */
    class StreamEditor
    {
        public:
            /** @brief Ends the editor with its connection. */
            virtual ~StreamEditor() = default;

            /**
             * @brief Takes the bytes that arrived and returns those to forward in their place.
             * @return Empty when the editor waits for more bytes.
             */
            [[nodiscard]] virtual std::vector<std::byte> edit(
                SushiRuntime::span<const std::byte> bytes) = 0;

        protected:
            StreamEditor() = default;
            StreamEditor(const StreamEditor&) = default;
            StreamEditor& operator=(const StreamEditor&) = default;
            StreamEditor(StreamEditor&&) = default;
            StreamEditor& operator=(StreamEditor&&) = default;
    };
} // namespace SushiRuntime::Distributed::Test
