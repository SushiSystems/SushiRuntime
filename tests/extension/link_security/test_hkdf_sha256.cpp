/**************************************************************************/
/* test_hkdf_sha256.cpp                                                   */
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
 * @file test_hkdf_sha256.cpp
 * @brief Tests hkdf_extract() and hkdf_expand() against the SHA-256 cases of RFC 5869.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/hkdf_sha256.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::array_from_hex;
using TestSupport::bytes_of;
using TestSupport::counting;
using TestSupport::to_hex;

namespace
{
    /** @brief Names the octets of a salt, a secret or a label. */
    using Octets = std::vector<std::uint8_t>;

    /** @brief Holds one case of RFC 5869, appendix A, and the values the RFC gives it. */
    struct DerivationRow
    {
        const char* meaning;          /**< Names the case in a test report. */
        Octets salt;                  /**< The salt of the case. */
        Octets secret;                /**< The input keying material of the case. */
        Octets label;                 /**< The info of the case. */
        const char* pseudorandom_key; /**< The published PRK. */
        const char* output;           /**< The published OKM. */
    };

    /** @brief Names a row by its meaning in a test report. */
    std::string name_of(const ::testing::TestParamInfo<DerivationRow>& info)
    {
        return info.param.meaning;
    }

    /** @brief Holds test cases 1 to 3 of RFC 5869, the ones over SHA-256. */
    const DerivationRow K_RFC_5869_CASES[] = {
        {"Case1", counting(0x00, 13), Octets(22, 0x0b), counting(0xf0, 10),
         "077709362c2e32df0ddc3f0dc47bba6390b6c73bb50f9c3122ec844ad7c2b3e5",
         "3cb25f25faacd57a90434f64d0362f2a2d2d0a90cf1a5a4c5db02d56ecc4c5bf"
         "34007208d5b887185865"},
        {"Case2LongInputsAndThreeBlocks", counting(0x60, 80), counting(0x00, 80),
         counting(0xb0, 80), "06a6b88c5853361a06104c9ceb35b45cef760014904671014a193f40c15fc244",
         "b11e398dc80327a1c8e7f78c596a49344f012eda2d4efad8a050cc4c19afa97c"
         "59045a99cac7827271cb41c65e590e09da3275600c2f09b8367793a9aca3db71"
         "cc30c58179ec3e87c14c01d5c1f3434f1d87"},
        {"Case3NoSaltAndNoLabel", {}, Octets(22, 0x0b), {},
         "19ef24a32c717b167f33a91d6f648bdf96596776afdb6377ac434c1c293ccb04",
         "8da4e775a563c18f715f802a063c5a31b8a11f5c5ee1879ec3454e5f3c738d2d"
         "9d201395faa4b61a96c8"},
    };
} // namespace

/** @brief Runs a test once per case of RFC 5869. */
class Small_HkdfSha256Test : public ::testing::TestWithParam<DerivationRow>
{
};

/** @brief Tests that the extraction returns the published pseudorandom key. */
TEST_P(Small_HkdfSha256Test, HkdfExtractReturnsThePublishedKey)
{
    const DerivationRow& row = GetParam();

    EXPECT_EQ(to_hex(hkdf_extract(bytes_of(row.salt), bytes_of(row.secret))),
              row.pseudorandom_key);
}

/** @brief Tests that the expansion of the published key fills the published output. */
TEST_P(Small_HkdfSha256Test, HkdfExpandFillsThePublishedOutput)
{
    const DerivationRow& row = GetParam();
    Octets output(std::string(row.output).size() / 2);

    hkdf_expand(array_from_hex<K_SHA256_DIGEST_BYTES>(row.pseudorandom_key), bytes_of(row.label),
                {output.data(), output.size()});

    EXPECT_EQ(to_hex(output), row.output);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_HkdfSha256Test, ::testing::ValuesIn(K_RFC_5869_CASES),
                         name_of);
