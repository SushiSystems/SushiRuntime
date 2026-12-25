/**************************************************************************/
/* test_x25519.cpp                                                        */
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
 * @file test_x25519.cpp
 * @brief Tests X25519 against the vectors of RFC 7748 and the points it must not accept.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <optional>
#include <string>
#include <string_view>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/x25519.hpp>

#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::array_from_hex;
using TestSupport::to_hex;

namespace
{
    /** @brief Holds the private key of Bob in section 6.1 of RFC 7748. */
    constexpr std::string_view K_BOB_PRIVATE =
        "5dab087e624a8a4b79e17f8b83800ee66f3bb1292618b6fd1c2f8b27ff88e0eb";

    /** @brief Holds the public key of Bob in section 6.1 of RFC 7748. */
    constexpr std::string_view K_BOB_PUBLIC =
        "de9edb7d7b7dc1b4d35b61c2ece435373f8343c85b78674dadfc7e146f882b4f";

    /** @brief Returns the private key that 64 hexadecimal digits name. */
    X25519Secret secret_of(std::string_view digits)
    {
        return X25519Secret(array_from_hex<K_X25519_BYTES>(digits));
    }

    /** @brief Returns the point that 64 hexadecimal digits name. */
    X25519Point point_of(std::string_view digits)
    {
        return array_from_hex<K_X25519_BYTES>(digits);
    }

    /** @brief Runs the iterated test of RFC 7748, section 5.2, and returns the last key. */
    std::string key_after(int rounds)
    {
        X25519Point point{9};
        X25519Secret key(point);
        for (int round = 0; round < rounds; ++round)
        {
            const X25519Secret next = x25519(key, point);
            std::copy(key.bytes().begin(), key.bytes().end(), point.begin());
            key = next;
        }
        return to_hex(key.bytes());
    }

    /** @brief Holds a multiplication and the product another source gives. */
    struct ProductRow
    {
        const char* meaning;          /**< Names the case in a test report. */
        std::string_view private_key; /**< The private key. */
        std::string_view point;       /**< The point it multiplies. */
        std::string_view product;     /**< The published product. */
    };

    /** @brief Names a row by its meaning in a test report. */
    std::string name_of(const ::testing::TestParamInfo<ProductRow>& info)
    {
        return info.param.meaning;
    }

    /** @brief Holds the vectors of RFC 7748, section 5.2, and three ways to write one point. */
    const ProductRow K_PRODUCTS[] = {
        {"FirstVector", "a546e36bf0527c9d3b16154b82465edd62144c0ac1fc5a18506a2244ba449ac4",
         "e6db6867583030db3594c1a424b15f7c726624ec26b3353b10a903a6d0ab1c4c",
         "c3da55379de9c6908e94ea4df28d084f32eccf03491c71f754b4075577a28552"},
        {"SecondVector", "4b66e9d4d1b4673c5ad22691957d6af5c11b6421e0ea01d42ca4169e7918ba0d",
         "e5210f12786811d3f4b7959d0538ae2c31dbe7106fc03c3efc4cd549c715a493",
         "95cbde9476e8907d7aade45cb4b873f88b595a68799fa152e6f8f7647aac7957"},
        {"BasePoint", K_BOB_PRIVATE,
         "0900000000000000000000000000000000000000000000000000000000000000", K_BOB_PUBLIC},
        {"BasePointWithTheHighestBitSet", K_BOB_PRIVATE,
         "0900000000000000000000000000000000000000000000000000000000000080", K_BOB_PUBLIC},
        {"BasePointPlusThePrime", K_BOB_PRIVATE,
         "f6ffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f", K_BOB_PUBLIC},
    };
} // namespace

/** @brief Runs a test once per multiplication whose product is known. */
class Small_X25519Product : public ::testing::TestWithParam<ProductRow>
{
};

/** @brief Tests that a product is the published one, however the point is written. */
TEST_P(Small_X25519Product, X25519ReturnsThePublishedProduct)
{
    const ProductRow& row = GetParam();

    EXPECT_EQ(to_hex(x25519(secret_of(row.private_key), point_of(row.point)).bytes()),
              row.product);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_X25519Product, ::testing::ValuesIn(K_PRODUCTS), name_of);

/** @brief Tests that one round of the iterated test gives the published key. */
TEST(Small_X25519, X25519ReturnsThePublishedKeyAfterOneRound)
{
    EXPECT_EQ(key_after(1), "422c8e7a6227d7bca1350b3e2bb7279f7897b87bb6854b783c60e80311ae3079");
}

/** @brief Tests that a hundred rounds, each on the last product, give the key OpenSSL gives. */
TEST(Medium_X25519, X25519ReturnsTheKeyOfOpenSSLAfterAHundredRounds)
{
    EXPECT_EQ(key_after(100), "b1a5a73158904c020866c13939dd7e1aa26852ee1d2609c92e5a8f1debe2150a");
}

/** @brief Tests that a thousand rounds, each on the last product, give the published key. */
TEST(Large_X25519, X25519ReturnsThePublishedKeyAfterAThousandRounds)
{
    EXPECT_EQ(key_after(1000),
              "684cf59ba83309552800ef566f2f4d3c1c3887c49360e3875f2eb94d99532c51");
}

/** @brief Tests that a private key gives the published public key. */
TEST(Small_X25519, X25519PublicKeyReturnsThePublishedKey)
{
    EXPECT_EQ(to_hex(x25519_public_key(secret_of(K_BOB_PRIVATE))), K_BOB_PUBLIC);
}

/** @brief Tests that one end finds the published shared value from the other's public key. */
TEST(Small_X25519, X25519SharedValueReturnsThePublishedValue)
{
    const X25519Point alice =
        point_of("8520f0098930a754748b7ddcb43ef75a0dbf3a0d26381af4eba4a98eaa9b4e6a");

    const std::optional<X25519Secret> shared =
        x25519_shared_value(secret_of(K_BOB_PRIVATE), alice);

    ASSERT_TRUE(shared.has_value());
    EXPECT_EQ(to_hex(shared->bytes()),
              "4a5d9d5ba4ce2de1728e3bf480350f25e07e21c947d19e3376f09b3c1e161742");
}

namespace
{
    /** @brief Holds a point that gives zero for every private key. */
    struct SmallOrderRow
    {
        const char* meaning;    /**< Names the case in a test report. */
        std::string_view point; /**< The point. */
    };

    /** @brief Names a point by its meaning in a test report. */
    std::string name_of_point(const ::testing::TestParamInfo<SmallOrderRow>& info)
    {
        return info.param.meaning;
    }

    const SmallOrderRow K_SMALL_ORDER_POINTS[] = {
        {"Zero", "0000000000000000000000000000000000000000000000000000000000000000"},
        {"One", "0100000000000000000000000000000000000000000000000000000000000000"},
        {"OrderEight", "e0eb7a7c3b41b8ae1656e3faf19fc46ada098deb9c32b1fd866205165f49b800"},
        {"ThePrimeLessOne", "ecffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f"},
        {"ThePrime", "edffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f"},
        {"ThePrimePlusOne", "eeffffffffffffffffffffffffffffffffffffffffffffffffffffffffffff7f"},
    };
} // namespace

/** @brief Runs a test once per point of small order. */
class Small_X25519SmallOrder : public ::testing::TestWithParam<SmallOrderRow>
{
};

/** @brief Tests that a public key which makes the shared value zero gives none. */
TEST_P(Small_X25519SmallOrder, X25519SharedValueRefusesThePoint)
{
    EXPECT_FALSE(
        x25519_shared_value(secret_of(K_BOB_PRIVATE), point_of(GetParam().point)).has_value());
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_X25519SmallOrder,
                         ::testing::ValuesIn(K_SMALL_ORDER_POINTS), name_of_point);
