/**************************************************************************/
/* test_link_keys.cpp                                                     */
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
 * @file test_link_keys.cpp
 * @brief Tests derive_link_keys(): its values and what changes them.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <set>
#include <string>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/link_security/link_keys.hpp>

#include "handshake_example.hpp"
#include "support/octet_text.hpp"

using namespace SushiRuntime::Distributed;
using TestSupport::bytes_of;
using TestSupport::example_secret;
using TestSupport::to_hex;

namespace
{
    /** @brief Returns a public key whose octets all hold @p value. */
    X25519Point point_of(std::uint8_t value)
    {
        X25519Point point;
        point.fill(value);
        return point;
    }

    /** @brief Returns a shared value whose octets all hold @p value. */
    X25519Secret shared_of(std::uint8_t value)
    {
        return X25519Secret(point_of(value));
    }

    /** @brief Returns the four values, master before worker, as text. */
    std::vector<std::string> texts_of(const LinkKeys& keys)
    {
        return {to_hex(keys.master_proof), to_hex(keys.worker_proof),
                to_hex(keys.master_key.bytes()), to_hex(keys.worker_key.bytes())};
    }

    /** @brief Holds a secret and the values another implementation derives from it. */
    struct DerivedRow
    {
        const char* meaning;              /**< Names the case in a test report. */
        std::vector<std::uint8_t> secret; /**< The cluster's secret. */
        std::vector<std::string> values;  /**< The two proofs, then the two keys. */
    };

    /** @brief Names a row by its meaning in a test report. */
    std::string name_of(const ::testing::TestParamInfo<DerivedRow>& info)
    {
        return info.param.meaning;
    }

    /**
     * @brief Holds the values for three filled inputs, computed with Python's hmac module.
     *
     * A change of a label, of an extraction or of the order of the keys changes the wire protocol.
     */
    const DerivedRow K_DERIVED[] = {
        {"Secret", example_secret(),
         {"7d077648df311d22afeccebac90c05c7b7995ad24c9cf7553f97680e095e09b3",
          "70e4bc80ed34aa38997f0bb0986217a9714f913b7739a9a93657d796ff94f29d",
          "606f26475ecd007c7feec6196c2422fd7abb128881c4b27444d660ba459e35a9",
          "507c1e4d346e83e8ac0185eed086d9e2d1e5b211f850e260c20b57be23c1f689"}},
        {"NoSecret", {},
         {"a5ad8b697f29340a47bdd27ddd59ea86d51c70d354fd3326967b776326e4e4af",
          "1fc2e132eece3e37c337efdbe95bf20837e89533e5a4582cad96bf10e8a708f1",
          "37ba8460b8eaf20a86f46e138a5dd408e02f2d55a4306ef624437aae4f8f9261",
          "62093e7648336caf4c1c9994a89a13b048eadae5c44af5799cb46086e49d12b7"}},
    };
} // namespace

/** @brief Runs a test once per secret whose values another implementation derived. */
class Small_LinkKeysTest : public ::testing::TestWithParam<DerivedRow>
{
};

/** @brief Tests that the four values are those of an independent implementation. */
TEST_P(Small_LinkKeysTest, DeriveLinkKeysMatchesAnIndependentImplementation)
{
    const DerivedRow& row = GetParam();

    EXPECT_EQ(texts_of(derive_link_keys(bytes_of(row.secret), shared_of(0x33), point_of(0x11),
                                        point_of(0x22))),
              row.values);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_LinkKeysTest, ::testing::ValuesIn(K_DERIVED), name_of);

namespace
{
    /** @brief Holds one difference between two connections. */
    struct DifferenceRow
    {
        const char* meaning;        /**< Names the difference in a test report. */
        std::uint8_t secret_change; /**< XORed into the last octet of the secret. */
        std::uint8_t shared_value;  /**< Fills the shared value. */
        std::uint8_t worker_key;    /**< Fills the worker's public key. */
        std::uint8_t master_key;    /**< Fills the master's public key. */
    };

    /** @brief Names a difference in a test report. */
    std::string name_of_difference(const ::testing::TestParamInfo<DifferenceRow>& info)
    {
        return info.param.meaning;
    }

    const DifferenceRow K_DIFFERENCES[] = {
        {"AnotherSecret", 0x01, 0x33, 0x11, 0x22},
        {"AnotherSharedValue", 0x00, 0x44, 0x11, 0x22},
        {"AnotherWorkerKey", 0x00, 0x33, 0x55, 0x22},
        {"AnotherMasterKey", 0x00, 0x33, 0x11, 0x55},
        {"KeysSwapped", 0x00, 0x33, 0x22, 0x11},
    };
} // namespace

/** @brief Runs a test once per way two connections can differ. */
class Small_LinkKeysDifference : public ::testing::TestWithParam<DifferenceRow>
{
};

/** @brief Tests that one other input changes both proofs and both keys. */
TEST_P(Small_LinkKeysDifference, DeriveLinkKeysSharesNoValueBetweenTwoConnections)
{
    const DifferenceRow& row = GetParam();
    std::vector<std::uint8_t> secret = example_secret();
    const std::vector<std::string> first = texts_of(
        derive_link_keys(bytes_of(secret), shared_of(0x33), point_of(0x11), point_of(0x22)));
    secret.back() ^= row.secret_change;

    const std::vector<std::string> second =
        texts_of(derive_link_keys(bytes_of(secret), shared_of(row.shared_value),
                                  point_of(row.worker_key), point_of(row.master_key)));

    std::set<std::string> values(first.begin(), first.end());
    values.insert(second.begin(), second.end());
    EXPECT_EQ(values.size(), 8u);
}

INSTANTIATE_TEST_SUITE_P(Rows, Small_LinkKeysDifference, ::testing::ValuesIn(K_DIFFERENCES),
                         name_of_difference);
