/**************************************************************************/
/* remote_part_runner.hpp                                                 */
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
 * @file remote_part_runner.hpp
 * @brief Declares RemotePartRunner, the PartRunner of workers' devices, which an extension installs.
 * @see modules/engine/task/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <SushiRuntime/task/part_runner.hpp>
#include <SushiRuntime/task/part_sink.hpp>

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        /**
         * @brief Runs a part on a worker's device: run() sends it and answers PartStart::counted(), and its end
         *        reaches the bound PartSink.
         * @see modules/engine/task/README.md
         */
        class RemotePartRunner : public PartRunner
        {
            public:
                /**
                 * @brief Receives the sink each part's end goes to; called before the first run(), while no run is
                 *        in flight. The sink outlives every call the runner makes.
                 */
                virtual void bind(PartSink& sink) = 0;
        };
    } // namespace Internal::Graph
} // namespace SushiRuntime
