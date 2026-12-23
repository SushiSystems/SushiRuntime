/**************************************************************************/
/* in_process_fabric_state.hpp                                            */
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
 * @file in_process_fabric_state.hpp
 * @brief Defines the state behind InProcessFabric, which its endpoints share in parts.
 * @author Mustafa Garip
 * @see modules/extension/in_process_transport/README.md
 */

#pragma once

#include <memory>

#include <SushiRuntime/in_process_transport/in_process_fabric.hpp>

#include "endpoint_registry.hpp"
#include "frame_faults.hpp"

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Holds the two parts of a fabric; each endpoint keeps the parts it uses.
         */
        struct InProcessFabric::Impl
        {
            /// @brief Knows the endpoints.
            const std::shared_ptr<EndpointRegistry> registry =
                std::make_shared<EndpointRegistry>();

            /// @brief Decides what befalls the frames between them.
            const std::shared_ptr<FrameFaults> faults = std::make_shared<FrameFaults>();
        };
    } // namespace Distributed
} // namespace SushiRuntime
