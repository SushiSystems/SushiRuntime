/**************************************************************************/
/* test_poly1305.cpp                                                      */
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
 * @file test_poly1305.cpp
 * @brief Tests Poly1305: the tags RFC 8439 publishes, a message in pieces and the padding.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <cstddef>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/poly1305.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::array_from_hex;
using TestSupport::counting;
using TestSupport::from_hex;
using TestSupport::to_hex;

namespace
{
    /** @brief Holds the key of the example in RFC 8439, section 2.5.2. */
    constexpr const char* K_KEY =
        "85d6be7857556d337f4452fe42d506a80103808afb0db2fd4abff6af4149f51b";

    /** @brief Returns the tag of a message fed in pieces of the given size. */
    std::string tag_of(const std::string& key, const std::vector<std::byte>& message,
                       std::size_t piece)
    {
        Poly1305 authenticator{Poly1305Key(array_from_hex<32>(key))};
        for (std::size_t offset = 0; offset < message.size(); offset += piece)
            authenticator.update(
                {message.data() + offset, std::min(piece, message.size() - offset)});
        return to_hex(authenticator.finish());
    }

    /** @brief Holds one message of RFC 8439 and the tag the RFC gives it. */
    struct TagRow
    {
        const char* meaning; /**< Names the case in a test report. */
        const char* key;     /**< The key; the octets past its last digit are zero. */
        const char* message; /**< The message. */
        const char* tag;     /**< The published tag. */
    };

    /** @brief Names a row by its meaning in a test report. */
    std::string name_of(const ::testing::TestParamInfo<TagRow>& info)
    {
        return info.param.meaning;
    }

    /**
     * @brief Holds the example of section 2.5.2 and cases 7 to 11 of appendix A.3.
     *
     * The cases of the appendix reach a sum at the modulus, at 2^128 and in the last reduction.
     */
    const TagRow K_RFC_8439_CASES[] = {
        {"Section252", K_KEY,
         "43727970746f6772617068696320466f72756d2052657365617263682047726f7570",
         "a8061dc1305136c6c22b8baf0c0127a9"},
        {"SumAtTheModulus", "02", "ffffffffffffffffffffffffffffffff",
         "03000000000000000000000000000000"},
        {"AddendCarriesPast128Bits",
         "02000000000000000000000000000000ffffffffffffffffffffffffffffffff",
         "02000000000000000000000000000000", "03000000000000000000000000000000"},
        {"CarryThroughEveryLimb", "01",
         "fffffffffffffffffffffffffffffffff0ffffffffffffffffffffffffffffff"
         "11000000000000000000000000000000",
         "05000000000000000000000000000000"},
        {"SumEqualToTheModulus", "01",
         "fffffffffffffffffffffffffffffffffbfefefefefefefefefefefefefefefe"
         "01010101010101010101010101010101",
         "00000000000000000000000000000000"},
        {"SumJustBelowTheModulus", "02", "fdffffffffffffffffffffffffffffff",
         "faffffffffffffffffffffffffffffff"},
    };
} // namespace

/** @brief Runs a test once per published message. */
class Small_Poly1305Test : public ::testing::TestWithParam<TagRow>
{
};

/** @brief Tests that the tag of a message is the published one. */
TEST_P(Small_Poly1305Test, Poly1305ReturnsThePublishedTag)
{
    const TagRow& row = GetParam();
    const std::vector<std::byte> message = from_hex<std::byte>(row.message);

    EXPECT_EQ(tag_of(row.key, message, message.size()), row.tag);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_Poly1305Test, ::testing::ValuesIn(K_RFC_8439_CASES),
                         name_of);

/** @brief Runs a test once per size of the pieces a message is fed in. */
class Small_Poly1305Piece : public ::testing::TestWithParam<std::size_t>
{
};

/** @brief Tests that a message fed in pieces has the tag of the whole message. */
TEST_P(Small_Poly1305Piece, Poly1305TakesAMessageInPieces)
{
    const std::vector<std::byte> message = counting<std::byte>(3, 100);

    EXPECT_EQ(tag_of(K_KEY, message, GetParam()), tag_of(K_KEY, message, message.size()));
}

INSTANTIATE_TEST_SUITE_P(Pieces, Small_Poly1305Piece,
                         ::testing::Values<std::size_t>(1, 7, 15, 16, 17, 33));

/** @brief Runs a test once per message size around a whole block. */
class Small_Poly1305Padding : public ::testing::TestWithParam<std::size_t>
{
};

/** @brief Tests that the padding equals zeros up to the next whole block. */
TEST_P(Small_Poly1305Padding, PadBlockAppendsZerosToTheNextWholeBlock)
{
    const std::vector<std::byte> message = counting<std::byte>(3, GetParam());
    std::vector<std::byte> padded = message;
    padded.resize((message.size() + 15) / 16 * 16);
    Poly1305 authenticator{Poly1305Key(array_from_hex<32>(K_KEY))};

    authenticator.update({message.data(), message.size()});
    authenticator.pad_block();

    EXPECT_EQ(to_hex(authenticator.finish()), tag_of(K_KEY, padded, 16));
}

INSTANTIATE_TEST_SUITE_P(Sizes, Small_Poly1305Padding,
                         ::testing::Values<std::size_t>(0, 1, 15, 16, 17, 32));
