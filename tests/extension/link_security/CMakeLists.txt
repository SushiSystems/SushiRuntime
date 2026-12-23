# CMakeLists.txt
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

sushiruntime_add_module_tests(
    MODULE link_security
    SOURCES
        test_chacha20.cpp
        test_chacha20_poly1305.cpp
        test_frame_decoder.cpp
        test_frame_encoder.cpp
        test_frame_opener.cpp
        test_frame_sealer.cpp
        test_handshake_key.cpp
        test_hkdf_sha256.cpp
        test_hmac_sha256.cpp
        test_link_handshake.cpp
        test_link_keys.cpp
        test_master_handshake.cpp
        test_octet_conversion.cpp
        test_poly1305.cpp
        test_random_octets.cpp
        test_secret_array.cpp
        test_secret_bytes.cpp
        test_sha256.cpp
        test_unproved_places.cpp
        test_worker_handshake.cpp
        test_x25519.cpp
    BENCHMARK_SOURCES
        benchmark_link_security.cpp)
