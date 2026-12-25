/**************************************************************************/
/* departure_words.hpp                                                    */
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
 * @file departure_words.hpp
 * @brief Declares the words both sides of a link log for why the other side is gone.
 * @author Mustafa Garip
 * @see modules/extension/wire/README.md
 */

#pragma once

#include <string>

#include <SushiRuntime/transport/transport.hpp>
#include <SushiRuntime/wire/wire_messages.hpp>

namespace SushiRuntime::Distributed::Wire
{
    /** @brief Returns the words a log line uses for the cause of a lost connection. */
    [[nodiscard]] inline const char* loss_cause_words(PeerLossCause cause) noexcept
    {
        switch (cause)
        {
            case PeerLossCause::ClosedByPeer:
                return "closed by the peer";
            case PeerLossCause::ClosedLocally:
                return "closed by this side";
            case PeerLossCause::IOFailed:
                return "read or write failed";
            case PeerLossCause::WriteStalled:
                return "write stalled";
            case PeerLossCause::MalformedFrame:
                return "malformed frame";
            case PeerLossCause::BadSeal:
                return "a frame was changed, lost or repeated on its way";
            case PeerLossCause::HandlerFailed:
                return "a frame handler failed";
        }
        return "unknown cause";
    }

    /** @brief Returns the words a log line uses for why a connection never became a peer. */
    [[nodiscard]] inline const char* refusal_cause_words(PeerRefusalCause cause) noexcept
    {
        switch (cause)
        {
            case PeerRefusalCause::WrongProof:
                return "it holds another secret";
            case PeerRefusalCause::VersionMismatch:
                return "it speaks another protocol version";
            case PeerRefusalCause::NotAHandshake:
                return "it sent no handshake";
            case PeerRefusalCause::TimedOut:
                return "it did not prove the secret in time";
            case PeerRefusalCause::PlaceTaken:
                return "a newer connection took its place";
            case PeerRefusalCause::Busy:
                return "as many peers are open as may be";
            case PeerRefusalCause::ConnectionEnded:
                return "the connection ended during the handshake";
            case PeerRefusalCause::NoKey:
                return "this side has no random numbers for the handshake";
        }
        return "unknown cause";
    }

    /** @brief Returns the words a log line uses for the reason a REJECT carries. */
    [[nodiscard]] inline const char* reject_reason_words(RejectReason reason) noexcept
    {
        switch (reason)
        {
            case RejectReason::Version:
                return "it speaks another protocol version";
            case RejectReason::Authentication:
                return "it does not accept the proof";
            case RejectReason::Malformed:
                return "it could not read a frame";
            case RejectReason::Busy:
                return "it takes no more peers";
        }
        return "unknown reason";
    }

    /** @brief Returns the words a log line uses for the reason a GOODBYE carries. */
    [[nodiscard]] inline const char* goodbye_reason_words(GoodbyeReason reason) noexcept
    {
        switch (reason)
        {
            case GoodbyeReason::Shutdown:
                return "shutdown";
            case GoodbyeReason::Liveness:
                return "liveness";
            case GoodbyeReason::Detach:
                return "detach";
        }
        return "unknown reason";
    }

    /** @brief Returns the words a log line uses for a GOODBYE: its reason, then its text if any. */
    [[nodiscard]] inline std::string goodbye_words(const GoodbyeMessage& goodbye)
    {
        std::string words = "said GOODBYE (";
        words.append(goodbye_reason_words(goodbye.reason)).append(")");
        if (!goodbye.text.empty())
            words.append(": ").append(goodbye.text);
        return words;
    }
} // namespace SushiRuntime::Distributed::Wire
