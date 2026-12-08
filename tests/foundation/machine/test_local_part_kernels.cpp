/**************************************************************************/
/* test_local_part_kernels.cpp                                            */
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
 * @file test_local_part_kernels.cpp
 * @brief Tests LocalPartKernels: a registered kernel receives the part and the parameters.
 * @see tests/foundation/machine/README.md
 * @author Mustafa Garip
 */

#include <cstdint>
#include <optional>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/machine/local_part_kernels.hpp>

using namespace SushiRuntime;

namespace
{
    /** @brief Returns a queue on a CPU device, or nothing when the machine offers none. */
    std::optional<sycl::queue> cpu_queue()
    {
        try
        {
            return sycl::queue(sycl::cpu_selector_v);
        }
        catch (const sycl::exception&)
        {
            return std::nullopt;
        }
    }
} // namespace

/** @brief Tests that submit() hands the registered kernel the part and the parameters. */
TEST(Small_LocalPartKernels, SubmitHandsTheKernelThePartAndTheParameters)
{
    std::optional<sycl::queue> queue = cpu_queue();
    if (!queue)
        GTEST_SKIP() << "No CPU device.";
    SplitPart seen;
    std::vector<std::uint64_t> seen_parameters;
    LocalPartKernels kernels;
    kernels.register_kernel("part.test"_op,
                            [&](const SplitPart& part, span<const std::uint64_t> parameters, sycl::queue&,
                                span<const sycl::event>, BoundOperands)
                            {
                                seen = part;
                                seen_parameters.assign(parameters.begin(), parameters.end());
                                return sycl::event();
                            });
    const std::vector<std::uint64_t> parameters = {7, 9};

    const Result<sycl::event> submitted =
        kernels.submit("part.test"_op, span<const std::uint64_t>(parameters.data(), parameters.size()),
                       SplitPart{0, 4, 8, 1, 2}, *queue, span<const sycl::event>(), BoundOperands());

    ASSERT_TRUE(submitted.has_value());
    EXPECT_EQ(seen, (SplitPart{0, 4, 8, 1, 2}));
    EXPECT_EQ(seen_parameters, parameters);
}

/** @brief Tests that an operation with no kernel is refused with InvalidArgument. */
TEST(Small_LocalPartKernels, AnOperationWithNoKernelIsRefused)
{
    std::optional<sycl::queue> queue = cpu_queue();
    if (!queue)
        GTEST_SKIP() << "No CPU device.";
    const LocalPartKernels kernels;

    const Result<sycl::event> submitted = kernels.submit("part.none"_op, span<const std::uint64_t>(),
                                                         SplitPart{0, 0, 1, 0, 1}, *queue,
                                                         span<const sycl::event>(), BoundOperands());

    ASSERT_FALSE(submitted.has_value());
    EXPECT_EQ(submitted.error().code, ErrorCode::InvalidArgument);
    EXPECT_FALSE(kernels.has("part.none"_op));
}
