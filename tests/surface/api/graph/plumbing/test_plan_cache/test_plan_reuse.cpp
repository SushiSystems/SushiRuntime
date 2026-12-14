/**************************************************************************/
/* test_plan_reuse.cpp                                                    */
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
 * @file test_plan_reuse.cpp
 * @brief Tests PlanCache reuse: a recording of equal shape keeps the plan and runs the new work.
 * @see tests/surface/api/graph/plumbing/README.md
 * @author Mustafa Garip
 */

#include <array>
#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/api/vocabulary/dynamic.hpp>
#include <SushiRuntime/core/determinism.hpp>
#include <SushiRuntime/core/operation_id.hpp>
#include <SushiRuntime/machine/node_split.hpp>
#include <SushiRuntime/placement/placement_rules.hpp>
#include <SushiRuntime/task/in_memory_offload_coordinator.hpp>

#include "support/host_runtime.hpp"
#include "support/installed_offload.hpp"
#include "support/runtime_environment.hpp"

using namespace SushiRuntime;

namespace
{
    /** @brief The two buffers every recording of these tests writes. */
    struct Targets
    {
        Buffer<int> first;  /**< Written by every recording. */
        Buffer<int> second; /**< Written by the recordings that differ in their buffer. */
    };

    /**
     * @brief Records one recording on a graph.
     * @param second True for the recording made after recorder().clear().
     * @param value The value the recorded work writes into first[0].
     */
    using Recording = std::function<void(Graph&, Targets&, bool second, int value)>;

    /** @brief Records one launch that writes value into first[0], with the options given. */
    void record_launch(Graph& graph, Targets& targets, int value, const NodeOptions& options)
    {
        int* out = targets.first.data();
        graph.add(std::size_t{1}, Reads{}, Writes(targets.first),
                  [out, value](std::size_t) { out[0] = value; }, options);
    }

    /** @brief Names one row of the shape table and the recording that differs in it. */
    struct ShapeRow
    {
        const char* part;    /**< The part of the shape the second recording changes. */
        Recording record;    /**< Records the first form, or the changed one when second is true. */
    };

    /** @brief Returns one row per part of the shape a test can change through Graph. */
    std::vector<ShapeRow> shape_rows()
    {
        return {
            {"node count", [](Graph& g, Targets& t, bool second, int value)
             {
                 record_launch(g, t, value, NodeOptions{});
                 if (second)
                     record_launch(g, t, value, NodeOptions{});
             }},
            {"rule name", [](Graph& g, Targets& t, bool second, int value)
             {
                 record_launch(g, t, value, NodeOptions{});
                 g.name(second ? "renamed" : "named");
             }},
            {"kind", [](Graph& g, Targets& t, bool second, int value)
             {
                 int* out = t.first.data();
                 if (second)
                     g.add_host(Reads{}, Writes(t.first), [out, value]() { out[0] = value; });
                 else
                     record_launch(g, t, value, NodeOptions{});
             }},
            {"access handle", [](Graph& g, Targets& t, bool second, int value)
             {
                 int* out = t.first.data();
                 g.add(std::size_t{1}, Reads{}, Writes(second ? t.second : t.first),
                       [out, value](std::size_t) { out[0] = value; });
             }},
            {"access offset", [](Graph& g, Targets& t, bool second, int value)
             {
                 int* out = t.first.data();
                 g.add(std::size_t{1}, Reads{},
                       Writes(t.first.region({second ? std::size_t{1} : std::size_t{0}, 1})),
                       [out, value](std::size_t) { out[0] = value; });
             }},
            {"access length", [](Graph& g, Targets& t, bool second, int value)
             {
                 int* out = t.first.data();
                 g.add(std::size_t{1}, Reads{},
                       Writes(t.first.region({0, second ? std::size_t{2} : std::size_t{1}})),
                       [out, value](std::size_t) { out[0] = value; });
             }},
            {"reads", [](Graph& g, Targets& t, bool second, int value)
             {
                 int* out = t.first.data();
                 if (second)
                     g.add(std::size_t{1}, Reads(t.second), Writes(t.first),
                           [out, value](std::size_t) { out[0] = value; });
                 else
                     g.add(std::size_t{1}, Reads{}, Writes(t.first),
                           [out, value](std::size_t) { out[0] = value; });
             }},
            {"stamp name", [](Graph& g, Targets& t, bool second, int value)
             {
                 NodeOptions options;
                 options.name = second ? "other" : "own";
                 record_launch(g, t, value, options);
             }},
            {"stamp origin", [](Graph& g, Targets& t, bool second, int value)
             {
                 NodeOptions options;
                 options.origin = second ? "other" : "own";
                 record_launch(g, t, value, options);
             }},
            {"stamp operation", [](Graph& g, Targets& t, bool second, int value)
             {
                 NodeOptions options;
                 options.operation = second ? "reuse.other"_op : "reuse.own"_op;
                 record_launch(g, t, value, options);
             }},
            {"stamp determinism", [](Graph& g, Targets& t, bool second, int value)
             {
                 NodeOptions options;
                 options.determinism = second ? Determinism::Tolerant : Determinism::Bitwise;
                 record_launch(g, t, value, options);
             }},
            {"stamp placement key", [](Graph& g, Targets& t, bool second, int value)
             {
                 NodeOptions options;
                 options.placement_key = second ? std::uint64_t{2} : std::uint64_t{1};
                 record_launch(g, t, value, options);
             }},
            {"stamp width", [](Graph& g, Targets& t, bool second, int value)
             {
                 NodeOptions options;
                 options.width = second ? std::size_t{2} : std::size_t{1};
                 record_launch(g, t, value, options);
             }},
            {"stamp parameters", [](Graph& g, Targets& t, bool second, int value)
             {
                 static constexpr std::array<std::uint64_t, 1> FIRST{1};
                 static constexpr std::array<std::uint64_t, 1> SECOND{2};
                 NodeOptions options;
                 options.parameters = second ? SECOND : FIRST;
                 record_launch(g, t, value, options);
             }},
        };
    }

    /** @brief Installs a declining in-memory coordinator on a runtime for one scope. */
    using InstalledCoordinator =
        TestSupport::InstalledOffload<Internal::Graph::InMemoryOffloadCoordinator>;

    /** @brief Fixture of the reuse tests that install a coordinator, which a host runtime does not take. */
    class Medium_PlanReuseOffload : public TestSupport::RuntimeTest
    {
    };

    /** @brief Fixture of the plan-reuse tests, which run graphs on a host runtime. */
    class Small_PlanReuse : public TestSupport::HostRuntimeTest
    {
        protected:
            /** @brief Makes the two target buffers, filled with zero. */
            Targets make_targets()
            {
                Targets targets{runtime().buffer<int>(2).value(), runtime().buffer<int>(2).value()};
                targets.first[0] = 0;
                targets.first[1] = 0;
                targets.second[0] = 0;
                targets.second[1] = 0;
                return targets;
            }
    };
} // namespace

/** @brief Tests that an equal recording after recorder().clear() runs the new work on the kept plan. */
TEST_F(Small_PlanReuse, AnEqualRecordingRunsTheNewWorkWithoutACompile)
{
    Targets targets = make_targets();
    auto graph = runtime().graph();
    record_launch(graph, targets, 1, NodeOptions{});
    graph.run().value();
    ASSERT_EQ(targets.first[0], 1);

    graph.recorder().clear();
    record_launch(graph, targets, 2, NodeOptions{});
    graph.run().value();

    EXPECT_EQ(targets.first[0], 2) << "the kept plan ran the work of the cleared recording";
    EXPECT_EQ(graph.compile_count(), 1u);
    EXPECT_EQ(graph.reuse_count(), 1u);
}

/** @brief Tests that a host node of an equal recording runs its new body. */
TEST_F(Small_PlanReuse, AnEqualHostRecordingRunsTheNewBody)
{
    Targets targets = make_targets();
    int* out = targets.first.data();
    auto graph = runtime().graph();
    graph.add_host(Reads{}, Writes(targets.first), [out]() { out[0] = 1; });
    graph.run().value();

    graph.recorder().clear();
    graph.add_host(Reads{}, Writes(targets.first), [out]() { out[0] = 7; });
    graph.run().value();

    EXPECT_EQ(targets.first[0], 7);
    EXPECT_EQ(graph.compile_count(), 1u);
    EXPECT_EQ(graph.reuse_count(), 1u);
}

/** @brief Tests that a recording differing in any one part of the shape compiles. */
TEST_F(Small_PlanReuse, EachPartOfTheShapeThatDiffersForcesACompile)
{
    for (const ShapeRow& row : shape_rows())
    {
        Targets targets = make_targets();
        auto graph = runtime().graph();
        row.record(graph, targets, false, 1);
        graph.run().value();

        graph.recorder().clear();
        row.record(graph, targets, true, 2);
        graph.run().value();

        EXPECT_EQ(targets.first[0], 2) << row.part;
        EXPECT_EQ(graph.compile_count(), 2u) << row.part;
        EXPECT_EQ(graph.reuse_count(), 0u) << row.part;
    }
}

/** @brief Tests that Graph::clear() keeps the plan for an equal recording, which runs its new work. */
TEST_F(Small_PlanReuse, AnEqualRecordingAfterGraphClearRunsTheNewWorkWithoutACompile)
{
    Targets targets = make_targets();
    auto graph = runtime().graph();
    record_launch(graph, targets, 1, NodeOptions{});
    graph.run().value();

    graph.clear();
    record_launch(graph, targets, 3, NodeOptions{});
    graph.run().value();

    EXPECT_EQ(targets.first[0], 3);
    EXPECT_EQ(graph.compile_count(), 1u);
    EXPECT_EQ(graph.reuse_count(), 1u);
}

/** @brief Tests that an equal late-bound recording runs its new kernel over its new live count. */
TEST_F(Small_PlanReuse, AnEqualLateBoundRecordingRunsTheNewLateValue)
{
    Targets targets = make_targets();
    int* out = targets.first.data();
    auto graph = runtime().graph();
    graph.add_dynamic(sized([] { return std::size_t{1}; }), std::size_t{2}, Reads{},
                      Writes(targets.first), [out](std::size_t i) { out[i] = 1; });
    graph.run().value();
    ASSERT_EQ(targets.first[1], 0);

    graph.recorder().clear();
    graph.add_dynamic(sized([] { return std::size_t{2}; }), std::size_t{2}, Reads{},
                      Writes(targets.first), [out](std::size_t i) { out[i] = 2; });
    graph.run().value();

    EXPECT_EQ(targets.first[0], 2);
    EXPECT_EQ(targets.first[1], 2) << "the kept node read the live count of the old controls";
    EXPECT_EQ(graph.compile_count(), 1u);
    EXPECT_EQ(graph.reuse_count(), 1u);
}

/** @brief Tests that a late-bound recording against a plain one of the same rule compiles. */
TEST_F(Small_PlanReuse, LateBindingsThatDifferForceACompile)
{
    Targets targets = make_targets();
    int* out = targets.first.data();
    auto graph = runtime().graph();
    graph.add_dynamic(sized([] { return std::size_t{1}; }), std::size_t{1}, Reads{},
                      Writes(targets.first), [out](std::size_t) { out[0] = 1; });
    graph.run().value();

    graph.recorder().clear();
    record_launch(graph, targets, 2, NodeOptions{});
    graph.run().value();

    EXPECT_EQ(targets.first[0], 2);
    EXPECT_EQ(graph.compile_count(), 2u);
    EXPECT_EQ(graph.reuse_count(), 0u);
}

/** @brief Tests that a reuse of a late-bound node keeps nothing its old provider captured. */
TEST_F(Small_PlanReuse, ALateBoundReuseKeepsNothingOfTheOldRecording)
{
    Targets targets = make_targets();
    int* out = targets.first.data();
    auto token = std::make_shared<int>(0);
    const std::weak_ptr<int> watched = token;
    auto graph = runtime().graph();
    graph.add_dynamic(sized([token] { return std::size_t{1}; }), std::size_t{1}, Reads{},
                      Writes(targets.first), [out](std::size_t) { out[0] = 1; });
    token.reset();
    graph.run().value();

    graph.recorder().clear();
    graph.add_dynamic(sized([] { return std::size_t{1}; }), std::size_t{1}, Reads{},
                      Writes(targets.first), [out](std::size_t) { out[0] = 2; });
    graph.run().value();

    ASSERT_EQ(graph.reuse_count(), 1u);
    EXPECT_TRUE(watched.expired());
}

/** @brief Tests that an equal State rule, recorded again after an even number of steps, runs its new kernel. */
TEST_F(Small_PlanReuse, AnEqualStateRecordingRunsTheNewRule)
{
    auto field = runtime().state<int>(1).value();
    field[0] = 0;
    field.next()[0] = 0;
    auto graph = runtime().graph();
    graph.add_rule(field, [](std::size_t i, const int* current, int* next) { next[i] = current[i] + 1; });
    graph.run(std::size_t{2}).value();
    ASSERT_EQ(field[0], 2);

    graph.recorder().clear();
    graph.add_rule(field, [](std::size_t i, const int* current, int* next) { next[i] = current[i] + 100; });
    graph.run(std::size_t{2}).value();

    EXPECT_EQ(field[0], 202);
    EXPECT_EQ(graph.compile_count(), 1u);
    EXPECT_EQ(graph.reuse_count(), 1u);
}

/** @brief Tests that a State rule over another State compiles. */
TEST_F(Small_PlanReuse, StateRegionsThatDifferForceACompile)
{
    auto first = runtime().state<int>(1).value();
    auto second = runtime().state<int>(2).value();
    first[0] = 0;
    second[0] = 0;
    auto graph = runtime().graph();
    graph.add_rule(first, [](std::size_t i, const int* current, int* next) { next[i] = current[i] + 1; });
    graph.run(std::size_t{2}).value();

    graph.recorder().clear();
    graph.add_rule(second, [](std::size_t i, const int* current, int* next) { next[i] = current[i] + 1; });
    graph.run(std::size_t{2}).value();

    EXPECT_EQ(second[0], 2);
    EXPECT_EQ(graph.compile_count(), 2u);
    EXPECT_EQ(graph.reuse_count(), 0u);
}

/** @brief Tests that a reuse of a recording with a State rule keeps nothing the old recording captured. */
TEST_F(Small_PlanReuse, AStateReuseKeepsNothingOfTheOldRecording)
{
    auto field = runtime().state<int>(1).value();
    field[0] = 0;
    auto token = std::make_shared<int>(1);
    const std::weak_ptr<int> watched = token;
    std::size_t ticks = 0;
    auto graph = runtime().graph();
    graph.add_rule(field, [](std::size_t i, const int* current, int* next) { next[i] = current[i] + 1; });
    graph.add_host([&ticks, token]() { ticks += static_cast<std::size_t>(*token); });
    token.reset();
    graph.run(std::size_t{2}).value();

    graph.recorder().clear();
    graph.add_rule(field, [](std::size_t i, const int* current, int* next) { next[i] = current[i]; });
    graph.add_host([&ticks]() { ++ticks; });
    graph.run(std::size_t{2}).value();

    ASSERT_EQ(graph.reuse_count(), 1u);
    EXPECT_TRUE(watched.expired());
}

namespace
{
    /** @brief Returns a split of one index that keeps every rule, with every field set. */
    NodeSplit reused_split()
    {
        NodeSplit split;
        split.extent = 1;
        split.reads = {OperandMap{0, RangeMap{WholeMap{4}}}};
        split.writes = {OperandMap{0, RangeMap{BandMap{0, 4}}}};
        split.operation = "plan_reuse.part"_op;
        split.parameters.assign(K_MAX_SPLIT_PARAMETERS, 7);
        split.grain = 1;
        split.cost = PartCost{CostTerm{0, 1, 0}, CostTerm{}};
        split.join = SplitJoin{JoinKind::Fold, "plan_reuse.fold"_op};
        return split;
    }

    /** @brief Names one field of a split and a change to it alone. */
    struct SplitFieldRow
    {
        const char* field;                      /**< The field the change touches. */
        std::function<void(NodeSplit&)> change; /**< Changes that field alone. */
        bool compiles = true;                   /**< Whether the second run compiles. */
    };

    /** @brief Returns a row that keeps the split equal, then one row per field of NodeSplit. */
    std::vector<SplitFieldRow> split_field_rows()
    {
        return {
            {"none", [](NodeSplit&) {}, false},
            {"axis", [](NodeSplit& s) { s.axis = 1; }},
            {"extent", [](NodeSplit& s) { s.extent = 2; }},
            {"reads", [](NodeSplit& s) { s.reads[0].map = RangeMap{BandMap{0, 4}}; }},
            {"writes", [](NodeSplit& s) { s.writes[0].map = RangeMap{WholeMap{4}}; }},
            {"operation", [](NodeSplit& s) { s.operation = "plan_reuse.other"_op; }},
            {"parameters", [](NodeSplit& s) { s.parameters[0] = 8; }},
            {"parameter word 20", [](NodeSplit& s) { s.parameters[20] = 8; }},
            {"grain", [](NodeSplit& s) { s.grain = 2; }},
            {"cost", [](NodeSplit& s) { s.cost.operations.fixed = 5; }},
            {"join", [](NodeSplit& s) { s.join = SplitJoin{}; }},
        };
    }
} // namespace

/** @brief Tests that an equal split reuses the plan and a split that differs in any one field forces a compile. */
TEST_F(Small_PlanReuse, AnEqualSplitReusesAndASplitThatDiffersInAnyOneFieldCompiles)
{
    for (const SplitFieldRow& row : split_field_rows())
    {
        Targets targets = make_targets();
        NodeOptions first;
        first.split = std::make_shared<NodeSplit>(reused_split());
        NodeSplit changed = reused_split();
        row.change(changed);
        NodeOptions second;
        second.split = std::make_shared<NodeSplit>(changed);
        auto graph = runtime().graph();
        record_launch(graph, targets, 1, first);
        graph.run().value();

        graph.recorder().clear();
        record_launch(graph, targets, 2, second);
        graph.run().value();

        EXPECT_EQ(targets.first[0], 2) << row.field;
        EXPECT_EQ(graph.compile_count(), row.compiles ? 2u : 1u) << row.field;
        EXPECT_EQ(graph.reuse_count(), row.compiles ? 0u : 1u) << row.field;
    }
}

/** @brief Tests that an installed coordinator is prepared again on a reuse, which runs the new work. */
TEST_F(Medium_PlanReuseOffload, AReuseUnderACoordinatorPreparesTheNodesAgain)
{
    const InstalledCoordinator installed(runtime());
    auto first = runtime().buffer<int>(1).value();
    first[0] = 0;
    int* out = first.data();
    auto graph = runtime().graph();
    graph.add_host(Reads{}, Writes(first), [out]() { out[0] = 1; });
    graph.run().value();

    graph.recorder().clear();
    graph.add_host(Reads{}, Writes(first), [out]() { out[0] = 2; });
    graph.run().value();

    EXPECT_EQ(first[0], 2);
    EXPECT_EQ(graph.compile_count(), 1u);
    EXPECT_EQ(graph.reuse_count(), 1u);
    EXPECT_EQ(installed.coordinator().prepare_count(), 2u);
}

/** @brief Tests that a reuse under a coordinator keeps nothing the old body captured. */
TEST_F(Medium_PlanReuseOffload, AReuseUnderACoordinatorKeepsNothingOfTheOldRecording)
{
    const InstalledCoordinator installed(runtime());
    auto first = runtime().buffer<int>(1).value();
    int* out = first.data();
    auto token = std::make_shared<int>(0);
    const std::weak_ptr<int> watched = token;
    auto graph = runtime().graph();
    graph.add_host(Reads{}, Writes(first), [out, token]() { out[0] = 1; });
    token.reset();
    graph.run().value();

    graph.recorder().clear();
    graph.add_host(Reads{}, Writes(first), [out]() { out[0] = 2; });
    graph.run().value();

    ASSERT_EQ(graph.reuse_count(), 1u);
    EXPECT_TRUE(watched.expired());
}

/** @brief Tests that a placement change between two equal recordings compiles. */
TEST_F(Small_PlanReuse, APlacementChangeForcesACompile)
{
    Targets targets = make_targets();
    auto graph = runtime().graph();
    record_launch(graph, targets, 1, NodeOptions{});
    graph.run().value();

    graph.recorder().clear();
    ASSERT_TRUE(static_cast<bool>(runtime().set_placement_rules(PlacementRules{})));
    record_launch(graph, targets, 2, NodeOptions{});
    graph.run().value();

    EXPECT_EQ(targets.first[0], 2);
    EXPECT_EQ(graph.compile_count(), 2u);
    EXPECT_EQ(graph.reuse_count(), 0u);
}

/** @brief Tests that a build on the restarted backing graph issues the indices of the first build. */
TEST_F(Small_PlanReuse, ARestartedGraphIssuesTheIndicesOfTheFirstBuild)
{
    Targets targets = make_targets();
    auto graph = runtime().graph();
    record_launch(graph, targets, 1, NodeOptions{});
    record_launch(graph, targets, 2, NodeOptions{});
    graph.run().value();
    const std::vector<std::uint32_t> first{graph.rule_registration(0), graph.rule_registration(1)};

    graph.clear();
    NodeOptions named;
    named.name = "rebuilt";
    record_launch(graph, targets, 1, named);
    record_launch(graph, targets, 2, NodeOptions{});
    graph.run().value();
    const std::vector<std::uint32_t> second{graph.rule_registration(0), graph.rule_registration(1)};

    EXPECT_EQ(graph.compile_count(), 2u);
    EXPECT_EQ(second, first);
}

/** @brief Tests that Graph::clear() hides rule registrations and reuse restores them without compiling. */
TEST_F(Small_PlanReuse, RuleRegistrationsHideOnClearAndReturnOnReuse)
{
    Targets targets = make_targets();
    auto graph = runtime().graph();
    record_launch(graph, targets, 1, NodeOptions{});
    graph.run().value();
    const std::uint32_t original = graph.rule_registration(0);
    ASSERT_NE(original, Detail::K_NO_REGISTRATION);

    graph.clear();
    EXPECT_EQ(graph.rule_registration(0), Detail::K_NO_REGISTRATION);

    record_launch(graph, targets, 5, NodeOptions{});
    graph.run().value();

    EXPECT_EQ(targets.first[0], 5);
    EXPECT_EQ(graph.compile_count(), 1u);
    EXPECT_EQ(graph.reuse_count(), 1u);
    EXPECT_EQ(graph.rule_registration(0), original);
}
