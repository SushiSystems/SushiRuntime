/**************************************************************************/
/* test_single_device_check.cpp                                           */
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
 * @file test_single_device_check.cpp
 * @brief Tests all_nodes_on_single_device against every fast-path invariant without a device.
 * @see tests/engine/graph/README.md
 * @author Mustafa Garip
 */

#include <cstddef>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/graph/single_device_check.hpp>
#include <SushiRuntime/handle/element_layout.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/memory/residency_directory.hpp>
#include <SushiRuntime/region/buffer_region.hpp>
#include <SushiRuntime/task/handle_location.hpp>
#include <SushiRuntime/task/node.hpp>

using namespace SushiRuntime;
using namespace SushiRuntime::Internal::Graph;
using namespace SushiRuntime::Internal::Memory;

namespace
{
    /** @brief Mints one handle described on @p home and resident on @p home. */
    GlobalHandle mint_resident_buffer(ResidencyDirectory& directory, MemorySpaceID home,
                                      void* address)
    {
        const MintOutcome minted = directory.mint(HandleKind::Buffer, HandleFlags::None);
        EXPECT_EQ(minted.status, HandleStatus::Ok);
        EXPECT_EQ(directory.describe(minted.handle, 64,
                                     ElementLayout{sizeof(float), alignof(float)}, home),
                  HandleStatus::Ok);
        EXPECT_EQ(directory.set_instance(minted.handle, home, address, USMKind::Device),
                  HandleStatus::Ok);
        return minted.handle;
    }

    /** @brief Builds one node reading @p read_handle and writing @p write_handle. */
    sushi_ptr<Node> make_node(GlobalHandle read_handle, GlobalHandle write_handle)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        if (!read_handle.is_null())
            node->io_reads_.push_back(BufferRegion{read_handle, 0, 64});
        if (!write_handle.is_null())
            node->io_writes_.push_back(BufferRegion{write_handle, 0, 64});
        return node;
    }
} // namespace

/** @brief Tests that nodes whose buffers are solely resident on the default device take the fast path. */
TEST(Small_SingleDeviceCheck, AcceptsGraphWhoseBuffersAreSolelyOnDefaultDevice)
{
    ResidencyDirectory directory(1u);
    int a = 0;
    int b = 0;
    const MemorySpaceID dev0 = device_memory_space(0);
    const GlobalHandle ha = mint_resident_buffer(directory, dev0, &a);
    const GlobalHandle hb = mint_resident_buffer(directory, dev0, &b);
    const std::vector<sushi_ptr<Node>> nodes{make_node(ha, hb)};

    EXPECT_TRUE(all_nodes_on_single_device(nodes, 0, false, directory));
}

/** @brief Tests that a node with a stated placement override refuses the fast path. */
TEST(Small_SingleDeviceCheck, RejectsNodeWithStatedPlacementOverride)
{
    ResidencyDirectory directory(1u);
    int a = 0;
    const GlobalHandle ha = mint_resident_buffer(directory, device_memory_space(0), &a);
    sushi_ptr<Node> node = make_node(ha, ha);
    node->place_on(0);
    const std::vector<sushi_ptr<Node>> nodes{node};

    EXPECT_FALSE(all_nodes_on_single_device(nodes, 0, false, directory));
}

/** @brief Tests that a node declaring a split refuses the fast path. */
TEST(Small_SingleDeviceCheck, RejectsNodeWithDeclaredSplit)
{
    ResidencyDirectory directory(1u);
    int a = 0;
    const GlobalHandle ha = mint_resident_buffer(directory, device_memory_space(0), &a);
    sushi_ptr<Node> node = make_node(ha, ha);
    node->declared_split = std::make_shared<NodeSplit>();
    const std::vector<sushi_ptr<Node>> nodes{node};

    EXPECT_FALSE(all_nodes_on_single_device(nodes, 0, false, directory));
}

/** @brief Tests that active placement rules refuse the fast path. */
TEST(Small_SingleDeviceCheck, RejectsWhenPlacementRulesAreActive)
{
    ResidencyDirectory directory(1u);
    int a = 0;
    const GlobalHandle ha = mint_resident_buffer(directory, device_memory_space(0), &a);
    const std::vector<sushi_ptr<Node>> nodes{make_node(ha, ha)};

    EXPECT_FALSE(all_nodes_on_single_device(nodes, 0, true, directory));
}

/** @brief Tests that a buffer homed on another device refuses the fast path. */
TEST(Small_SingleDeviceCheck, RejectsBufferHomedOnAnotherDevice)
{
    ResidencyDirectory directory(1u);
    int a = 0;
    const GlobalHandle ha = mint_resident_buffer(directory, device_memory_space(1), &a);
    const std::vector<sushi_ptr<Node>> nodes{make_node(ha, GlobalHandle{})};

    EXPECT_FALSE(all_nodes_on_single_device(nodes, 0, false, directory));
}

/** @brief Tests that a buffer with an extra valid copy on another space refuses the fast path. */
TEST(Small_SingleDeviceCheck, RejectsBufferWithCopyOnAnotherSpace)
{
    ResidencyDirectory directory(1u);
    int a = 0;
    int b = 0;
    const GlobalHandle ha = mint_resident_buffer(directory, device_memory_space(0), &a);
    ASSERT_EQ(directory.set_instance(ha, device_memory_space(1), &b, USMKind::Device),
              HandleStatus::Ok);
    const std::vector<sushi_ptr<Node>> nodes{make_node(ha, GlobalHandle{})};

    EXPECT_FALSE(all_nodes_on_single_device(nodes, 0, false, directory));
}
