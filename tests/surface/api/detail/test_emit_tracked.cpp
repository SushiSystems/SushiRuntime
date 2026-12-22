/**************************************************************************/
/* test_emit_tracked.cpp                                                  */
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
 * @file test_emit_tracked.cpp
 * @brief Tests launch_node(), range_node(), raw_node() and operand_raw_node(): the width each states and the work each runs.
 * @see tests/surface/api/detail/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/api/detail/emit_tracked.hpp>
#include <SushiRuntime/handle/global_handle.hpp>

#include "description_runner.hpp"
#include "support/buffer_contents.hpp"
#include "support/host_runtime.hpp"
#include "support/kernel_math.hpp"
#include "support/runtime_environment.hpp"
#include "support/handle_table.hpp"

using namespace SushiRuntime;

namespace
{
    /** @brief Holds the elements every launch here covers. */
    constexpr std::size_t K_COUNT = 16;

    /** @brief Fixture of the test that runs a launch description on a host runtime. */
    class Small_EmitTrackedRun : public TestSupport::HostRuntimeTest
    {
    };

    /** @brief Fixture of the tests that run a raw description on the program's runtime. */
    class Medium_EmitTracked : public TestSupport::RuntimeTest
    {
    };
} // namespace

/** @brief Tests the kind and the width of a launch description. */
TEST(Small_EmitTracked, ALaunchNodeStatesItsKindAndWidth)
{
    int target = 0;

    const Detail::NodeDescription description = Detail::launch_node(
        {}, {TestSupport::region_at(&target)}, K_COUNT, [](std::size_t) {});

    EXPECT_EQ(description.kind, Detail::NodeKind::Kernel);
    EXPECT_EQ(description.width, K_COUNT);
}

/** @brief Tests that a launch over a count runs the kernel once per index. */
TEST_F(Small_EmitTrackedRun, ALaunchRunsOncePerIndex)
{
    auto data = runtime().buffer<int>(K_COUNT).value();
    TestSupport::fill_with(data, 0);
    int* const words = data.data();
    const Detail::NodeDescription description = Detail::launch_node(
        {}, {TestSupport::region_at(words)}, K_COUNT,
        [words](std::size_t index) { words[index] += static_cast<int>(index); });

    description.host_form();

    EXPECT_EQ(TestSupport::contents(data), TestSupport::ramp<int>(K_COUNT));
}

/** @brief Tests that a range description states the width it was given. */
TEST(Small_EmitTracked, ARangeNodeStatesItsWidth)
{
    int target = 0;

    const Detail::NodeDescription description = Detail::range_node(
        {}, {TestSupport::region_at(&target)}, K_COUNT, [](std::size_t, std::size_t, sycl::handler&) {});

    EXPECT_EQ(description.width, K_COUNT);
}

/** @brief Tests that a range kernel is handed the whole range and the handler. */
TEST_F(Medium_EmitTracked, ARangeKernelGetsTheWholeRange)
{
    auto data = runtime().buffer<int>(1).value();
    TestSupport::fill_with(data, 0);
    int* const words = data.data();
    const Detail::NodeDescription description = Detail::range_node(
        {}, {TestSupport::region_at(words)}, K_COUNT,
        [words](std::size_t begin, std::size_t end, sycl::handler& handler)
        {
            handler.single_task([words, begin, end] { TestSupport::store_range_width(words, begin, end); });
        });

    Testing::run_description(runtime(), description);

    EXPECT_EQ(TestSupport::contents(data), std::vector<int>{static_cast<int>(K_COUNT)});
}

/** @brief Tests that a raw command group keeps the width the caller states. */
TEST(Small_EmitTracked, ARawNodeKeepsTheStatedWidth)
{
    int target = 0;

    const Detail::NodeDescription description = Detail::raw_node(
        {}, {TestSupport::region_at(&target)}, [](sycl::handler&) {}, 9);

    EXPECT_EQ(description.width, 9u);
}

/** @brief Tests that a raw command group bound by handle keeps its handles in order, leaves the homes to the directory and is rebindable. */
TEST(Small_EmitTracked, ARawNodeBoundByHandleIsRebindableWithItsHandlesInOrder)
{
    int target = 0;
    const GlobalHandle first(0, 0, HandleKind::Buffer, HandleFlags::None, 1, 3);
    const GlobalHandle second(0, 0, HandleKind::Buffer, HandleFlags::None, 2, 5);

    const Detail::NodeDescription description = Detail::operand_raw_node(
        {}, {TestSupport::region_at(&target)}, {second, first}, [](sycl::handler&) {}, 9);

    EXPECT_EQ(description.kind, Detail::NodeKind::Kernel);
    EXPECT_EQ(description.submit_form, Detail::SubmitForm::Fixed);
    EXPECT_EQ(description.pointer_handles, (std::vector<GlobalHandle>{second, first}));
    EXPECT_TRUE(description.pointer_homes.empty()) << "the directory gives each home";
    EXPECT_TRUE(description.rebindable) << "the command group reads only its bound operands";
}

/** @brief Tests that a raw command group recorded with an empty handle list stays fixed to the home of its data. */
TEST(Small_EmitTracked, ARawNodeBoundToNoHandleStaysFixedToHome)
{
    int target = 0;

    const Detail::NodeDescription description = Detail::operand_raw_node(
        {}, {TestSupport::region_at(&target)}, {}, [](sycl::handler&) {}, 9);

    EXPECT_FALSE(description.rebindable) << "the command group captured addresses of its own";
}

/** @brief Tests that the command group of a raw description runs. */
TEST_F(Medium_EmitTracked, ARawNodeRunsItsCommandGroup)
{
    auto data = runtime().buffer<int>(1).value();
    TestSupport::fill_with(data, 0);
    int* const words = data.data();
    const Detail::NodeDescription description = Detail::raw_node(
        {}, {TestSupport::region_at(words)},
        [words](sycl::handler& handler) { handler.single_task([words] { TestSupport::store_value(words, 0, 3); }); }, 9);

    Testing::run_description(runtime(), description);

    EXPECT_EQ(TestSupport::contents(data), std::vector<int>{3});
}
