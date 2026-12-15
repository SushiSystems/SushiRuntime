/**************************************************************************/
/* row_arguments.hpp                                                      */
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
 * @file row_arguments.hpp
 * @brief Declares row_arguments(), the command line that measures one row alone.
 * @author Mustafa Garip
 * @see applications/benchmarks/graph_runtimes/README.md
 */

#pragma once

#include <cstddef>
#include <string>

#include "runner_case.hpp"

namespace GraphRuntimes
{
    /**
     * @brief Returns the options, separated by single spaces, that select the row @p label
     *        names and no other, timed over @p samples samples after @p warmups untimed ones.
     */
    [[nodiscard]] std::string row_arguments(const CaseLabel& label, std::size_t samples,
                                            std::size_t warmups);
} // namespace GraphRuntimes
