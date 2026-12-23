/**************************************************************************/
/* refused_step.hpp                                                       */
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
 * @file refused_step.hpp
 * @brief Defines refused_step(), the step of a handshake that has failed.
 * @author Mustafa Garip
 * @see modules/extension/link_security/README.md
 */

#pragma once

#include <string>
#include <utility>

#include <SushiRuntime/transport/transport.hpp>

#include <SushiRuntime/link_security/link_handshake.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /** @brief Returns the step that ends a handshake for a refusal, with nothing to send. */
        [[nodiscard]] inline HandshakeStep refused_step(PeerRefusal refusal)
        {
            HandshakeStep step;
            step.state = HandshakeState::Refused;
            step.refusal = std::move(refusal);
            return step;
        }

        /** @brief Returns the step that ends a handshake for a cause, put in words if any. */
        [[nodiscard]] inline HandshakeStep refused_step(PeerRefusalCause cause,
                                                        std::string text = std::string())
        {
            PeerRefusal refusal;
            refusal.cause = cause;
            refusal.text = std::move(text);
            return refused_step(std::move(refusal));
        }
    } // namespace Distributed
} // namespace SushiRuntime
