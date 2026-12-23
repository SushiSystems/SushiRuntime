# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module(
    NAME link_security TIER extension INTERNAL
    SOURCES
        chacha20.cpp
        chacha20_poly1305.cpp
        frame_decoder.cpp
        frame_encoder.cpp
        frame_opener.cpp
        frame_sealer.cpp
        handshake_frame.cpp
        handshake_key.cpp
        hkdf_sha256.cpp
        hmac_sha256.cpp
        link_keys.cpp
        master_handshake.cpp
        poly1305.cpp
        random_octets.cpp
        secret_bytes.cpp
        sha256.cpp
        unproved_places.cpp
        worker_handshake.cpp
        x25519.cpp
    DEPENDS core transport wire)
