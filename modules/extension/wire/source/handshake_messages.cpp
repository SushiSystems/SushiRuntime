/**************************************************************************/
/* handshake_messages.cpp                                                 */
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
 * @file handshake_messages.cpp
 * @brief Encodes and decodes HELLO, CHALLENGE and PROOF.
 * @author Mustafa Garip
 * @see modules/extension/wire/README.md
 */

#include <SushiRuntime/wire/handshake_messages.hpp>

namespace SushiRuntime::Distributed::Wire
{
    CodecStatus HelloMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_bytes({worker_key.data(), worker_key.size()});
        return writer.status();
    }

    DecodeResult HelloMessage::decode(SushiRuntime::span<const std::byte> payload,
                                      HelloMessage& out)
    {
        FieldReader reader(payload);
        reader.read_bytes({out.worker_key.data(), out.worker_key.size()});
        return reader.finish();
    }

    CodecStatus ChallengeMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_bytes({master_key.data(), master_key.size()});
        writer.put_bytes({master_proof.data(), master_proof.size()});
        return writer.status();
    }

    DecodeResult ChallengeMessage::decode(SushiRuntime::span<const std::byte> payload,
                                          ChallengeMessage& out)
    {
        FieldReader reader(payload);
        reader.read_bytes({out.master_key.data(), out.master_key.size()});
        reader.read_bytes({out.master_proof.data(), out.master_proof.size()});
        return reader.finish();
    }

    CodecStatus ProofMessage::encode(std::vector<std::byte>& out) const
    {
        FieldWriter writer(out);
        writer.put_bytes({worker_proof.data(), worker_proof.size()});
        return writer.status();
    }

    DecodeResult ProofMessage::decode(SushiRuntime::span<const std::byte> payload,
                                      ProofMessage& out)
    {
        FieldReader reader(payload);
        reader.read_bytes({out.worker_proof.data(), out.worker_proof.size()});
        return reader.finish();
    }
} // namespace SushiRuntime::Distributed::Wire
