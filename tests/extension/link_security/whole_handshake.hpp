/**************************************************************************/
/* whole_handshake.hpp                                                    */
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
 * @file whole_handshake.hpp
 * @brief Runs the two sides of a LinkHandshake against each other in memory.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <algorithm>
#include <cstddef>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/link_handshake.hpp>

namespace TestSupport
{

/** @brief Holds a read size longer than any frame of the handshake. */
inline constexpr std::size_t K_WHOLE_FRAMES = 1024;

/** @brief Holds how both sides of one handshake ended. */
struct HandshakeOutcome
{
    SushiRuntime::Distributed::HandshakeStep worker; /**< The worker's last step. */
    SushiRuntime::Distributed::HandshakeStep master; /**< The master's last step. */
};

/**
 * @brief Gives one side a frame of the other, in reads of at most @p piece bytes.
 * @return The step of the read that ended the frame or the handshake.
 */
[[nodiscard]] inline SushiRuntime::Distributed::HandshakeStep
deliver(SushiRuntime::Distributed::LinkHandshake& side, const std::vector<std::byte>& frame,
        std::size_t piece)
{
    using SushiRuntime::Distributed::HandshakeState;
    SushiRuntime::Distributed::HandshakeStep step;
    std::size_t offset = 0;
    while (offset < frame.size() && step.state == HandshakeState::Open)
    {
        const std::size_t count = std::min({piece, side.wanted(), frame.size() - offset});
        step = side.take({frame.data() + offset, count});
        offset += count;
    }
    return step;
}

/** @brief Runs a whole handshake between two sides, in reads of at most @p piece bytes. */
[[nodiscard]] inline HandshakeOutcome
shake_hands(SushiRuntime::Distributed::LinkHandshake& worker,
            SushiRuntime::Distributed::LinkHandshake& master, std::size_t piece = K_WHOLE_FRAMES)
{
    HandshakeOutcome outcome;
    EXPECT_EQ(master.open().state, SushiRuntime::Distributed::HandshakeState::Open);
    outcome.master = deliver(master, worker.open().reply, piece);
    outcome.worker = deliver(worker, outcome.master.reply, piece);
    if (!outcome.worker.reply.empty())
        outcome.master = deliver(master, outcome.worker.reply, piece);
    return outcome;
}

} // namespace TestSupport
