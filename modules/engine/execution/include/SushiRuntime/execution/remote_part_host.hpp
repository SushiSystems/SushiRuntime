/**************************************************************************/
/* remote_part_host.hpp                                                   */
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
 * @file remote_part_host.hpp
 * @brief Declares RemotePartHost, the engine port that takes the runner of the parts placed on workers.
 * @author Mustafa Garip
 * @see modules/engine/execution/README.md
 */

#pragma once

namespace SushiRuntime
{
    namespace Internal::Graph
    {
        class RemotePartRunner;
    }

    namespace Internal::Execution
    {
        /**
         * @brief Takes the runner of the parts of a split node placed on workers' devices.
         *
         * SchedulerExecutionEngine implements it; an engine that runs no split node does not, and RuntimeContext
         * keeps the installed runner without handing it on.
         * @see modules/engine/execution/README.md
         */
        class RemotePartHost
        {
            public:
                /** @brief Releases nothing. */
                virtual ~RemotePartHost() = default;

                /**
                 * @brief Hands the engine the runner its runs send workers' parts through.
                 * @param runner Not owned; null removes the installed one.
                 * @pre No run is in flight.
                 */
                virtual void install_remote_parts(Internal::Graph::RemotePartRunner* runner) = 0;

            protected:
                RemotePartHost() = default;
                RemotePartHost(const RemotePartHost&) = default;
                RemotePartHost& operator=(const RemotePartHost&) = default;
                RemotePartHost(RemotePartHost&&) = default;
                RemotePartHost& operator=(RemotePartHost&&) = default;
        };
    } // namespace Internal::Execution
} // namespace SushiRuntime
