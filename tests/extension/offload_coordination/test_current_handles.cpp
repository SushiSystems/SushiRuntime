/**************************************************************************/
/* test_current_handles.cpp                                               */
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
 * @file test_current_handles.cpp
 * @brief Tests CurrentHandles: the buffers a node names now, each at its current version.
 * @see tests/extension/offload_coordination/README.md
 * @author Mustafa Garip
 */

#include <cstdint>

#include <gtest/gtest.h>

#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/offload_state.hpp>

#include <SushiRuntime/offload_coordination/current_handles.hpp>

#include "offload_rig.hpp"

namespace OffloadTests
{
    /** @brief Reads the handles of marked nodes. */
    class Small_CurrentHandles : public OffloadRig
    {
        protected:
            /// @brief The object under test.
            CurrentHandles handles;
    };

    /** @brief Tests that a buffer raised after the marking is read at its newest version. */
    TEST_F(Small_CurrentHandles, AFixedNodeNamesItsBuffersAtTheirNewestVersion)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        mark({node});
        const GlobalHandle raised = handles_.place(first_.data());
        buffers_.bump_handles(span<const GlobalHandle>(&raised, 1));

        ASSERT_TRUE(handles.read(buffers_, *node->offload_state()));

        ASSERT_EQ(handles.inputs().size(), 1u);
        EXPECT_EQ(handles.inputs()[0].id, raised);
        EXPECT_EQ(handles.inputs()[0].version, version_of(first_.data()));
        ASSERT_EQ(handles.outputs().size(), 1u);
        EXPECT_EQ(handles.outputs()[0].id, handles_.place(second_.data()));
    }

    /** @brief Tests that a double-buffered node names what its live lists hold at the call. */
    TEST_F(Small_CurrentHandles, ADoubleBufferedNodeNamesWhatItsListsHoldNow)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        node->offload().live_reads = live_list(1, first_.data());
        node->offload().live_writes = live_list(1, second_.data());
        mark({node});
        node->offload().live_reads->assign(1, handles_.place(second_.data()));
        node->offload().live_writes->assign(1, handles_.place(first_.data()));

        ASSERT_TRUE(handles.read(buffers_, *node->offload_state()));

        EXPECT_EQ(handles.inputs()[0].id, handles_.place(second_.data()));
        EXPECT_EQ(handles.outputs()[0].id, handles_.place(first_.data()));
    }

    /** @brief Tests that a node over a buffer that is not shared any more names nothing. */
    TEST_F(Small_CurrentHandles, ABufferThatIsNotSharedLeavesNothingHeld)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        mark({node});
        buffers_.unshare(handles_.place(second_.data()));

        EXPECT_FALSE(handles.read(buffers_, *node->offload_state()));

        EXPECT_TRUE(handles.inputs().empty());
        EXPECT_TRUE(handles.outputs().empty());
        EXPECT_EQ(handles.input_bytes(), 0u);
    }

    /** @brief Tests that the bytes a node reads are the bytes of every input and no output. */
    TEST_F(Small_CurrentHandles, TheInputBytesAreThoseOfEveryBufferRead)
    {
        const sushi_ptr<Node> node =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        node->io_reads_.emplace_back(handles_.place(second_.data()));
        mark({node});

        ASSERT_TRUE(handles.read(buffers_, *node->offload_state()));

        EXPECT_EQ(handles.input_bytes(), 2 * sizeof(Storage));
    }

    /** @brief Tests that a second read forgets the node before it. */
    TEST_F(Small_CurrentHandles, AReusedObjectHoldsOnlyTheLastNode)
    {
        const sushi_ptr<Node> before =
            fixed_node(K_KNOWN_OPERATION, first_.data(), second_.data());
        const sushi_ptr<Node> after =
            fixed_node(K_KNOWN_OPERATION, second_.data(), first_.data());
        mark({before, after});
        ASSERT_TRUE(handles.read(buffers_, *before->offload_state()));

        ASSERT_TRUE(handles.read(buffers_, *after->offload_state()));

        ASSERT_EQ(handles.inputs().size(), 1u);
        EXPECT_EQ(handles.inputs()[0].id, handles_.place(second_.data()));
        ASSERT_EQ(handles.outputs().size(), 1u);
        EXPECT_EQ(handles.outputs()[0].id, handles_.place(first_.data()));
    }
} // namespace OffloadTests
