/**************************************************************************/
/* test_capture_fingerprint.cpp                                           */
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
 * @file test_capture_fingerprint.cpp
 * @brief Tests that a CaptureFingerprint equals another only for the same type and bytes it knows.
 * @see tests/foundation/core/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstddef>
#include <string>

#include <gtest/gtest.h>

#include <SushiRuntime/core/capture_fingerprint.hpp>

using SushiRuntime::Detail::CaptureFingerprint;

namespace
{
    /** @brief Stands for one kernel's type. */
    struct FirstKernel
    {
        int offset; /**< A captured value. */
    };

    /** @brief Stands for another kernel's type with the same layout as FirstKernel. */
    struct SecondKernel
    {
        int offset; /**< A captured value. */
    };

    /** @brief Fills a capture larger than CaptureFingerprint::K_MAX_CAPTURE_BYTES. */
    using OversizedCapture = std::array<char, CaptureFingerprint::K_MAX_CAPTURE_BYTES + 1>;
} // namespace

/** @brief Tests that two captures of one type and equal bytes have equal fingerprints. */
TEST(Small_CaptureFingerprint, EqualBytesOfOneTypeAreEqual)
{
    const CaptureFingerprint first = CaptureFingerprint::of<FirstKernel>(FirstKernel{7}, std::size_t{64});
    const CaptureFingerprint second = CaptureFingerprint::of<FirstKernel>(FirstKernel{7}, std::size_t{64});

    EXPECT_TRUE(first == second);
}

/** @brief Tests that a different captured value makes the fingerprints differ. */
TEST(Small_CaptureFingerprint, ADifferentCapturedValueDiffers)
{
    const CaptureFingerprint first = CaptureFingerprint::of<FirstKernel>(FirstKernel{7}, std::size_t{64});
    const CaptureFingerprint second = CaptureFingerprint::of<FirstKernel>(FirstKernel{8}, std::size_t{64});

    EXPECT_TRUE(first != second);
}

/** @brief Tests that equal bytes submitted by two types differ, since their kernels' code differs. */
TEST(Small_CaptureFingerprint, EqualBytesOfTwoTypesDiffer)
{
    const CaptureFingerprint first = CaptureFingerprint::of<FirstKernel>(FirstKernel{7});
    const CaptureFingerprint second = CaptureFingerprint::of<SecondKernel>(SecondKernel{7});

    EXPECT_TRUE(first != second);
}

/** @brief Tests that a part that is not trivially copyable leaves a fingerprint that equals nothing. */
TEST(Small_CaptureFingerprint, ACaptureThatIsNotTriviallyCopyableIsUnknown)
{
    const CaptureFingerprint fingerprint = CaptureFingerprint::of<FirstKernel>(std::string("name"));

    EXPECT_FALSE(fingerprint.is_known());
    EXPECT_TRUE(fingerprint != fingerprint);
}

/** @brief Tests that a capture with unknown bytes still names its kernel, so one type matches itself. */
TEST(Small_CaptureFingerprint, AnUnknownCaptureKeepsItsKernel)
{
    const CaptureFingerprint first = CaptureFingerprint::of<FirstKernel>(std::string("first"));
    const CaptureFingerprint second = CaptureFingerprint::of<FirstKernel>(std::string("second"));
    const CaptureFingerprint other = CaptureFingerprint::of<SecondKernel>(std::string("first"));

    EXPECT_TRUE(first.has_same_kernel(second));
    EXPECT_FALSE(first.has_same_kernel(other));
}

/** @brief Tests that a capture over K_MAX_CAPTURE_BYTES is not fingerprinted. */
TEST(Small_CaptureFingerprint, ACaptureOverTheLimitIsUnknown)
{
    const CaptureFingerprint fingerprint = CaptureFingerprint::of<FirstKernel>(OversizedCapture{});

    EXPECT_FALSE(fingerprint.is_known());
}

/** @brief Tests that a different bound pointer makes two fingerprints of one capture differ. */
TEST(Small_CaptureFingerprint, ADifferentBoundPointerDiffers)
{
    int first_buffer = 0;
    int second_buffer = 0;
    CaptureFingerprint first = CaptureFingerprint::of<FirstKernel>(FirstKernel{7});
    CaptureFingerprint second = CaptureFingerprint::of<FirstKernel>(FirstKernel{7});

    first.add_pointer(&first_buffer);
    second.add_pointer(&second_buffer);

    EXPECT_TRUE(first != second);
}

/** @brief Tests that bound pointers past K_MAX_POINTER_BYTES leave the fingerprint unknown. */
TEST(Small_CaptureFingerprint, PointersPastTheLimitMakeItUnknown)
{
    static_assert(CaptureFingerprint::K_MAX_POINTER_BYTES == 8 * sizeof(void*), "eight pointers fit");
    const std::array<int, 9> buffers{};
    CaptureFingerprint fingerprint = CaptureFingerprint::of<FirstKernel>(FirstKernel{7});
    fingerprint.add_pointer(&buffers[0]);
    fingerprint.add_pointer(&buffers[1]);
    fingerprint.add_pointer(&buffers[2]);
    fingerprint.add_pointer(&buffers[3]);
    fingerprint.add_pointer(&buffers[4]);
    fingerprint.add_pointer(&buffers[5]);
    fingerprint.add_pointer(&buffers[6]);
    fingerprint.add_pointer(&buffers[7]);
    const bool known_with_eight = fingerprint.is_known();

    fingerprint.add_pointer(&buffers[8]);

    EXPECT_TRUE(known_with_eight);
    EXPECT_FALSE(fingerprint.is_known());
}

/** @brief Tests that a fingerprint built empty knows neither bytes nor a kernel. */
TEST(Small_CaptureFingerprint, ADefaultFingerprintIsUnknown)
{
    const CaptureFingerprint fingerprint;

    EXPECT_FALSE(fingerprint.is_known());
    EXPECT_FALSE(fingerprint.has_same_kernel(fingerprint));
}
