/**************************************************************************/
/* test_host_access_guard.cpp                                             */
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
 * @file test_host_access_guard.cpp
 * @brief Tests that a debug build reports a host access to memory a run in flight writes.
 * @see tests/surface/api/data/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <future>
#include <string>
#include <type_traits>
#include <vector>

#include <gtest/gtest.h>

#include <SushiLog/log/log_level.hpp>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/host_access_guard.hpp>
#include <SushiRuntime/api/data/state.hpp>
#include <SushiRuntime/api/graph/graph.hpp>
#include <SushiRuntime/api/graph/node_options.hpp>
#include <SushiRuntime/api/graph/run_batch.hpp>
#include <SushiRuntime/api/graph/run_handle.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/api/vocabulary/dynamic.hpp>
#include <SushiRuntime/core/assert.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>

#include "support/background_run.hpp"
#include "support/host_runtime.hpp"
#include "support/runtime_environment.hpp"

using namespace SushiRuntime;

namespace
{
    /** @brief An index of a class type, as sycl::id<1> is one. */
    struct ConvertibleIndex
    {
        std::size_t value; /**< The index. */

        /** @brief Returns the index. */
        operator std::size_t() const { return value; }
    };

    /** @brief Returns the line of the call, as an accessor's defaulted parameter takes it. */
    constexpr int line_of_call(Detail::CallSite site = Detail::CallSite::current())
    {
        return site.line;
    }

    /** @brief Returns the line that wrote an index, as operator[] takes it. */
    constexpr int line_of_index(Detail::LocatedIndex index)
    {
        return index.site.line;
    }

    static_assert(line_of_call() == __LINE__, "a defaulted call site names the caller's line");
    static_assert(line_of_index(3) == __LINE__, "an index names the line that wrote it");
} // namespace

/** @brief Tests that operator[] takes an index of a class type that converts to std::size_t. */
TEST(Small_HostAccessGuard, AnIndexOfAClassTypeKeepsItsValue)
{
    const Detail::HostIndex index = ConvertibleIndex{7};

    EXPECT_EQ(static_cast<std::size_t>(index), 7u);
}

#if SR_ENABLE_ASSERTIONS
namespace
{
    /** @brief Longest wait for the other thread of a medium test. */
    constexpr auto K_LIMIT = std::chrono::seconds(5);

    /** @brief Elements of every buffer the tests make. */
    constexpr std::size_t K_COUNT = 4;

    /**
     * @brief Returns the opening of the record of an access made on @p line of this file.
     *
     * icpx spells a call site's file without its folders and __FILE__ with them.
     */
    std::string site(int line)
    {
        return std::string(__builtin_FILE()) + ":" + std::to_string(line) + ": ";
    }

    /** @brief Returns the messages of the ERROR records seen so far. */
    std::vector<std::string> errors(const TestRunner::LogCapture& capture)
    {
        std::vector<std::string> messages;
        for (const TestRunner::CapturedRecord& record : capture.records())
            if (record.level == SushiLog::LogLevel::Error)
                messages.push_back(record.message);
        return messages;
    }

    /** @brief Reads one element and returns the line of the access. */
    int touch_element(const Buffer<int>& buffer)
    {
        static_cast<void>(buffer[0]); return __LINE__;
    }

    /** @brief Takes the span and returns the line of the access. */
    int touch_span(const Buffer<int>& buffer)
    {
        static_cast<void>(buffer.host()); return __LINE__;
    }

    /** @brief Reads a window and returns the line of the access. */
    int touch_read_window(const Buffer<int>& buffer)
    {
        static_cast<void>(buffer.read_range({0, 1})); return __LINE__;
    }

    /** @brief Writes a window and returns the line of the access. */
    int touch_written_window(const Buffer<int>& buffer)
    {
        const std::vector<int> one{1};
        static_cast<void>(buffer.write_range({1, 1}, one)); return __LINE__;
    }
} // namespace

/** @brief Names one accessor of a Buffer and makes one access through it. */
struct AccessorRow
{
    /** @brief The accessor, as the record names it. */
    const char* name;

    /** @brief Makes the access and returns the line it stands on. */
    int (*touch)(const Buffer<int>& buffer);
};

/**
 * @brief Fixture of a graph "extraction" whose node "writer" writes one buffer and reads another.
 *
 * Its host runtime runs no node before the test waits, so a started step stays in flight as long
 * as the test needs.
 */
class Small_HostAccessDuringRun : public TestSupport::HostRuntimeTest
{
    protected:
        /** @brief Records the graph. */
        Small_HostAccessDuringRun()
        {
            NodeOptions options;
            options.name = "writer";
            graph_.set_label("extraction");
            int* const target = written_.data();
            graph_.add_host(
                Reads(read_), Writes(written_), [target]() { target[0] += 1; }, options);
        }

        /** @brief Written by the node. */
        Buffer<int> written_ = runtime().buffer<int>(K_COUNT).value();

        /** @brief Read by the node. */
        Buffer<int> read_ = runtime().buffer<int>(K_COUNT).value();

        /** @brief The graph. */
        Graph graph_ = runtime().graph();
};

/** @brief Fixture of the tests that make one access through each accessor of a Buffer. */
class Small_HostAccessor : public Small_HostAccessDuringRun,
                           public ::testing::WithParamInterface<AccessorRow>
{
};

/** @brief Tests that each accessor is reported once, at the caller's file and line. */
TEST_P(Small_HostAccessor, IsReportedAtTheCallersLineWhileARunWritesTheBuffer)
{
    const TestRunner::LogCapture capture;
    auto step = graph_.run_async().value();

    const int line = GetParam().touch(written_);

    const std::vector<std::string> reported = errors(capture);
    step.wait().value();
    ASSERT_EQ(reported.size(), 1u);
    EXPECT_EQ(reported.front().rfind(site(line) + GetParam().name, 0), 0u) << reported.front();
}

INSTANTIATE_TEST_SUITE_P(
    Rows, Small_HostAccessor,
    ::testing::Values(AccessorRow{"Buffer::operator[]", &touch_element},
                      AccessorRow{"Buffer::host", &touch_span},
                      AccessorRow{"Buffer::read_range", &touch_read_window},
                      AccessorRow{"Buffer::write_range", &touch_written_window}),
    [](const ::testing::TestParamInfo<AccessorRow>& row)
    {
        return std::to_string(row.index);
    });

/** @brief Tests that the record names the buffer's handle, the graph and the node. */
TEST_F(Small_HostAccessDuringRun, TheRecordNamesTheBufferTheGraphAndTheNode)
{
    const TestRunner::LogCapture capture;
    auto step = graph_.run_async().value();

    static_cast<void>(written_[0]);

    const std::string buffer = "buffer " + std::to_string(written_.handle().slot()) +
                               " generation " + std::to_string(written_.handle().generation());
    EXPECT_TRUE(capture.has_message(SushiLog::LogLevel::Error, buffer));
    EXPECT_TRUE(capture.has_message(SushiLog::LogLevel::Error, "'extraction' (node 'writer')"));
    step.wait().value();
}

/** @brief Tests that one line that reads every element of a buffer is reported once per run. */
TEST_F(Small_HostAccessDuringRun, ALoopOverTheElementsIsReportedOnce)
{
    const TestRunner::LogCapture capture;
    auto step = graph_.run_async().value();

    for (std::size_t i = 0; i < K_COUNT; ++i)
        static_cast<void>(written_[i]);

    EXPECT_EQ(errors(capture).size(), 1u);
    step.wait().value();
}

/** @brief Tests that a read after wait() is silent. */
TEST_F(Small_HostAccessDuringRun, AReadAfterWaitIsSilent)
{
    const TestRunner::LogCapture capture;
    graph_.run_async().value().wait().value();

    static_cast<void>(written_[0]);

    EXPECT_TRUE(errors(capture).empty());
}

/** @brief Tests that a read is silent once the step has finished, before anyone waits for it. */
TEST_F(Small_HostAccessDuringRun, AReadOfAFinishedStepIsSilent)
{
    const TestRunner::LogCapture capture;
    auto step = graph_.run_async().value();
    executor().run_all();
    ASSERT_TRUE(step.ready());

    static_cast<void>(written_[0]);

    EXPECT_TRUE(errors(capture).empty());
    step.wait().value();
}

/** @brief Tests that a read of a buffer the run only reads is silent. */
TEST_F(Small_HostAccessDuringRun, AReadOfABufferTheRunOnlyReadsIsSilent)
{
    const TestRunner::LogCapture capture;
    auto step = graph_.run_async().value();

    static_cast<void>(read_[0]);

    EXPECT_TRUE(errors(capture).empty());
    step.wait().value();
}

/** @brief Tests that a read of Residency::Host memory a run writes is silent. */
TEST_F(Small_HostAccessDuringRun, AReadOfHostMemoryTheRunWritesIsSilent)
{
    auto counter = runtime().buffer<int>(1, DeviceIndex{0}, Residency::Host).value();
    auto graph = runtime().graph();
    graph.add_host(Reads{}, Writes(counter), [target = counter.data()]() { target[0] = 1; });
    const TestRunner::LogCapture capture;
    auto step = graph.run_async().value();

    static_cast<void>(counter[0]);

    EXPECT_TRUE(errors(capture).empty());
    step.wait().value();
}

/** @brief Tests that a node's body that touches its own buffer through the handle is silent. */
TEST_F(Small_HostAccessDuringRun, ANodesOwnBodyIsSilent)
{
    auto graph = runtime().graph();
    graph.add_host(Reads{}, Writes(written_), [this]() { written_[0] = 1; });
    const TestRunner::LogCapture capture;

    graph.run_async().value().wait().value();

    EXPECT_TRUE(errors(capture).empty());
}

/** @brief Tests that the stop test of run_until() may read what the step before it wrote. */
TEST_F(Small_HostAccessDuringRun, TheStopTestOfABlockingRunIsSilent)
{
    written_[0] = 0;
    const TestRunner::LogCapture capture;

    graph_.run_until([this]() { return written_[0] >= 3; }).value();

    EXPECT_TRUE(errors(capture).empty());
}

/** @brief Tests that a read of a buffer whose only writer is switched off is silent. */
TEST_F(Small_HostAccessDuringRun, AReadBesideADisabledWriterIsSilent)
{
    auto graph = runtime().graph();
    graph.add_dynamic(when([]() { return false; }), K_COUNT, Reads{}, Writes(written_),
                      [target = written_.data()](std::size_t i) { target[i] = 1; });
    const TestRunner::LogCapture capture;
    auto step = graph.run_async().value();

    static_cast<void>(written_[0]);

    EXPECT_TRUE(errors(capture).empty());
    step.wait().value();
}

/** @brief Fixture of the tests of a State stepped by its rule. */
class Small_StateAccessDuringRun : public TestSupport::HostRuntimeTest
{
    protected:
        /** @brief Records the rule next = current + 1. */
        Small_StateAccessDuringRun()
        {
            graph_.add_rule(field_, [](std::size_t i, const int* current, int* next)
                            { next[i] = current[i] + 1; });
        }

        /** @brief The State. */
        State<int> field_ = runtime().state<int>(K_COUNT).value();

        /** @brief The graph of the rule. */
        Graph graph_ = runtime().graph();
};

/** @brief Tests that one step never reports the current field, before or after a swap. */
TEST_F(Small_StateAccessDuringRun, TheCurrentFieldIsSilentInEachSingleStep)
{
    const TestRunner::LogCapture capture;

    auto first = graph_.run_async().value();
    static_cast<void>(field_[0]);
    first.wait().value();
    auto second = graph_.run_async().value();
    static_cast<void>(field_[0]);
    second.wait().value();

    EXPECT_TRUE(errors(capture).empty());
}

/** @brief Tests that a pending run of two steps, which writes both fields, reports a read. */
TEST_F(Small_StateAccessDuringRun, ARunOfTwoStepsReportsTheCurrentField)
{
    const TestRunner::LogCapture capture;
    auto pending = RunBatch().add(graph_, 2).run_async().value();

    static_cast<void>(field_[0]); const int line = __LINE__;

    const std::vector<std::string> reported = errors(capture);
    pending.wait().value();
    ASSERT_EQ(reported.size(), 1u);
    EXPECT_EQ(reported.front().rfind(site(line) + "State::operator[]", 0), 0u) << reported.front();
}

/** @brief Fixture of the test that needs a second thread, which runs on the program's runtime. */
class Medium_HostAccessDuringRun : public TestSupport::RuntimeTest
{
};

/** @brief Tests that a read is reported while another thread's blocking run writes the buffer. */
TEST_F(Medium_HostAccessDuringRun, AReadBesideABlockingRunOfAnotherThreadIsReported)
{
    auto written = runtime().buffer<int>(K_COUNT).value();
    std::promise<void> entered;
    std::promise<void> released;
    auto graph = runtime().graph();
    graph.add_host(Reads{}, Writes(written), [&entered, gate = released.get_future().share()]()
    {
        entered.set_value();
        static_cast<void>(gate.wait_for(K_LIMIT));
    });
    const TestRunner::LogCapture capture;
    TestSupport::BackgroundRun run(graph);
    ASSERT_EQ(entered.get_future().wait_for(K_LIMIT), std::future_status::ready);

    static_cast<void>(written[0]); const int line = __LINE__;

    released.set_value();
    ASSERT_TRUE(run.succeeded(K_LIMIT));
    EXPECT_TRUE(capture.has_message(SushiLog::LogLevel::Error, site(line) + "Buffer::operator[]"));
}
#else
/** @brief Tests that a release build has the plain index type and no extra parameter. */
TEST(Small_HostAccessGuard, AReleaseBuildChangesNoSignature)
{
    EXPECT_TRUE((std::is_same<Detail::HostIndex, std::size_t>::value));
    using HostSpan = span<int> (Buffer<int>::*)() const;
    EXPECT_TRUE((std::is_same<decltype(&Buffer<int>::host), HostSpan>::value));
}
#endif
