/**************************************************************************/
/* test_task_scheduler.cpp                                                */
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
 * @file test_task_scheduler.cpp
 * @brief Tests the TaskScheduler: device placement, the offload seam, exact execution, steal order and the log lines of its pool.
 * @see tests/engine/scheduler/README.md
 * @author Mustafa Garip
 */

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <future>
#include <memory>
#include <mutex>
#include <optional>
#include <stdexcept>
#include <string>
#include <thread>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiLog/log/log_level.hpp>
#include <SushiRuntime/core/cancel_signal.hpp>
#include <SushiRuntime/core/common.hpp>
#include <SushiRuntime/core/seeded_executor.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/sushi_ptr.hpp>
#include <SushiRuntime/device/device_queue_set.hpp>
#include <SushiRuntime/device/in_memory_queue_factory.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/machine/device_description.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/pin_policy.hpp>
#include <SushiRuntime/memory/host_usm_source.hpp>
#include <SushiRuntime/memory/usm_allocator.hpp>
#include <SushiRuntime/probe_tasks/atomic_counter_task.hpp>
#include <SushiRuntime/runtime_assembly/context_factory.hpp>
#include <SushiRuntime/device/in_memory_queue_factory.hpp>
#include <SushiRuntime/runtime_assembly/scheduler_factory.hpp>
#include <SushiRuntime/scheduler/manual_idle_pause.hpp>
#include <SushiRuntime/scheduler/task_scheduler.hpp>
#include <SushiRuntime/scheduler/worker_pool_settings.hpp>
#include <SushiRuntime/sycl/sycl_compat.hpp>
#include <SushiRuntime/task/in_memory_offload_coordinator.hpp>
#include <SushiRuntime/task/late_bindings.hpp>
#include <SushiRuntime/task/node.hpp>
#include <SushiRuntime/task/task.hpp>
#include <SushiRuntime/test_runner/log_capture.hpp>
#include <SushiRuntime/topology/in_memory_topology_provider.hpp>
#include <SushiRuntime/topology/matrix_distance_model.hpp>
#include <SushiRuntime/topology/topology_view.hpp>

#include "support/host_context.hpp"
#include "support/host_runtime.hpp"
#include "support/submitting_threads.hpp"
#include "support/handle_table.hpp"

using namespace SushiRuntime;
using SushiRuntime::Internal::Graph::Node;
using SushiRuntime::Internal::Scheduler::TaskScheduler;
using SushiRuntime::Internal::Scheduler::WorkerPoolSettings;
using TestSupport::SubmittingThreads;

namespace
{
    /** @brief Stands for "handed a queue of no entry", and for a node whose work did not run. */
    constexpr std::size_t K_NO_DEVICE = static_cast<std::size_t>(-1);

    /** @brief Builds an inventory of @p count host entries, all on NUMA node 0. */
    std::vector<DeviceDescription> host_entries(std::size_t count)
    {
        std::vector<DeviceDescription> entries(count);
        for (DeviceDescription& entry : entries)
        {
            entry.name = "in-memory";
            entry.kind = DeviceKind::CPU;
            entry.numa_node = 0;
        }
        return entries;
    }

    /** @brief Builds a distance matrix of @p nodes NUMA nodes: 10 to itself, 21 to another. */
    std::vector<std::vector<int>> distances_between(int nodes)
    {
        std::vector<std::vector<int>> matrix(static_cast<std::size_t>(nodes),
                                             std::vector<int>(static_cast<std::size_t>(nodes), 21));
        for (std::size_t node = 0; node < matrix.size(); ++node)
            matrix[node][node] = 10;
        return matrix;
    }

    /** @brief Builds a core map that gives core i the NUMA node i modulo @p nodes, for @p cores cores. */
    std::vector<int> cores_alternating_over(std::size_t cores, int nodes)
    {
        std::vector<int> map;
        for (std::size_t core = 0; core < cores; ++core)
            map.push_back(static_cast<int>(core) % nodes);
        return map;
    }

    /**
     * @brief Owns what a scheduler is built on: a topology, a device set and an allocator.
     *
     * The device set builds its queues through an InMemoryQueueFactory and the allocator takes
     * host memory, so building the parts touches no accelerator, and the entries' queues differ.
     */
    class Hardware
    {
        public:
            /**
             * @brief Builds the parts.
             * @param entries Host entries of the set; none for a scheduler that only constructs.
             * @param core_to_numa NUMA node of each logical core; empty for a machine with no core map.
             * @param nodes NUMA nodes the distance model knows.
             */
            Hardware(std::vector<DeviceDescription> entries, std::vector<int> core_to_numa, int nodes)
                : topology_(Internal::Topology::InMemoryTopologyProvider({}, std::move(core_to_numa)),
                            std::make_shared<Internal::Topology::MatrixDistanceModel>(distances_between(nodes))),
                  devices_(entries, std::make_unique<Internal::Device::InMemoryQueueFactory>(entries.size()), false),
                  memory_(Internal::Memory::make_host_usm_source(entries.size()))
            {
            }

            /** @brief Builds a scheduler of @p settings over the parts, without starting it. */
            std::unique_ptr<TaskScheduler> make(const WorkerPoolSettings& settings)
            {
                return std::make_unique<TaskScheduler>(settings, topology_, devices_, memory_, handles_.resolver());
            }

            /** @brief Builds a scheduler of @p settings whose rounds run on @p executor, without starting it. */
            std::unique_ptr<TaskScheduler> make(const WorkerPoolSettings& settings, Executor& executor)
            {
                std::unique_ptr<TaskScheduler> scheduler = make(settings);
                scheduler->set_executor(&executor);
                return scheduler;
            }

            /** @brief Returns the device set. */
            Internal::Device::DeviceQueueSet& devices() noexcept { return devices_; }

            /** @brief Returns the allocator over the device set. */
            Internal::Memory::USMAllocator& memory() noexcept { return memory_; }

        private:
            /// @brief The topology the scheduler reads its core map and distances from.
            Internal::Topology::TopologyView topology_;
            /// @brief The entries a scheduler dispatches to.
            Internal::Device::DeviceQueueSet devices_;
            /// @brief Allocator over the entries; it answers which entries share a context.
            Internal::Memory::USMAllocator memory_;
            /// @brief Resolves the handles of the nodes the scheduler places.
            TestSupport::HandleTable handles_;
    };

    /** @brief Builds hardware with no device entry and the given core map, for a scheduler that only constructs. */
    std::unique_ptr<Hardware> hardware_without_devices(std::vector<int> core_to_numa, int nodes)
    {
        return std::make_unique<Hardware>(std::vector<DeviceDescription>{},
                                          std::move(core_to_numa), nodes);
    }

    /** @brief Builds a host node that submits device work and records the queue it is handed.
     *  @param handed Receives a copy of the queue; must outlive the node. */
    sushi_ptr<Node> make_recording_node(std::optional<sycl::queue>& handed)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->mode = Node::ExecutionMode::Host;
        node->host_work = [&handed](sycl::queue& queue, const std::vector<sycl::event>&)
        {
            handed = queue;
            return sycl::event{};
        };
        return node;
    }

    /** @brief Builds a host node that adds one to @p runs when the pool runs it.
     *  @param runs Must outlive the node. */
    sushi_ptr<Node> make_counting_node(std::atomic<int>& runs)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->mode = Node::ExecutionMode::Host;
        node->submits_device_work_ = false;
        node->native_work = [&runs] { runs.fetch_add(1, std::memory_order_relaxed); };
        return node;
    }

    /** @brief Builds a host node that fulfils @p ran when the pool runs it.
     *  @param ran Must outlive the node; the node runs once. */
    sushi_ptr<Node> make_announcing_node(std::promise<void>& ran)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->mode = Node::ExecutionMode::Host;
        node->submits_device_work_ = false;
        node->native_work = [&ran] { ran.set_value(); };
        return node;
    }

    /** @brief Builds a counting node the scheduler offers to the coordinator. */
    sushi_ptr<Node> make_offloadable_node(std::atomic<int>& runs)
    {
        sushi_ptr<Node> node = make_counting_node(runs);
        node->offload().offloadable = true;
        return node;
    }

    /** @brief Builds a host node that closes the run of @p scheduler, as an engine's sentinel does. */
    sushi_ptr<Node> make_closing_node(TaskScheduler& scheduler)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->mode = Node::ExecutionMode::Host;
        node->submits_device_work_ = false;
        node->native_work = [&scheduler] { scheduler.close_run(); };
        return node;
    }

    /** @brief Counts the ends of runs it is told of, through the int at @p count. */
    void count_run_end(void* count) noexcept
    {
        ++*static_cast<int*>(count);
    }

    /** @brief Builds a host node whose work throws, which fails the run. */
    sushi_ptr<Node> make_throwing_node()
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->mode = Node::ExecutionMode::Host;
        node->submits_device_work_ = false;
        node->native_work = [] { throw std::runtime_error("offload seam test failure"); };
        return node;
    }

    /** @brief Builds @p count counting nodes that add to @p ran. */
    std::vector<sushi_ptr<Node>> counting_nodes(std::atomic<int>& ran, int count)
    {
        std::vector<sushi_ptr<Node>> nodes;
        for (int index = 0; index < count; ++index)
            nodes.push_back(make_counting_node(ran));
        return nodes;
    }

    /** @brief Submits every node of @p nodes to @p scheduler. */
    void submit_all(TaskScheduler& scheduler, const std::vector<sushi_ptr<Node>>& nodes)
    {
        for (const sushi_ptr<Node>& node : nodes)
            scheduler.submit(node.get());
    }

    /** @brief Submits @p count counter tasks that add to @p executed. */
    void submit_counters(TaskScheduler& scheduler, std::atomic<size_t>& executed, std::size_t count)
    {
        for (std::size_t index = 0; index < count; ++index)
            scheduler.submit(new SushiRuntime::Test::AtomicCounterTask(executed));
    }

    /** @brief Counts the captured records of @p level and @p module whose message holds @p text. */
    std::size_t count_lines(const TestRunner::LogCapture& capture, SushiLog::LogLevel level,
                            const std::string& module, const std::string& text)
    {
        std::size_t lines = 0;
        for (const TestRunner::CapturedRecord& record : capture.records())
        {
            if (record.level == level && record.module == module && record.message.find(text) != std::string::npos)
                ++lines;
        }
        return lines;
    }

    /**
     * @brief Builds schedulers over a host context whose rounds run on a SeededExecutor.
     *
     * No worker thread starts: settle() runs every posted round on the test's thread.
     */
    class SteppedScheduler
    {
        public:
            /** @brief Builds a host context of one device. */
            SteppedScheduler() : context_(TestSupport::make_host_context())
            {
            }

            /** @brief Builds a scheduler of @p workers floating workers on the executor, without starting it. */
            std::unique_ptr<TaskScheduler> make(std::size_t workers)
            {
                auto scheduler = std::make_unique<TaskScheduler>(WorkerPoolSettings{workers, 0, PinPolicy::Float},
                                                                 context_->topology(), context_->devices(),
                                                                 context_->memory(), context_->handle_ports().residency_reader);
                scheduler->set_executor(&executor_);
                return scheduler;
            }

            /** @brief Runs every posted round, and the rounds they post, on the calling thread. */
            void settle()
            {
                while (executor_.run_one())
                {
                }
            }

        private:
            /// @brief Runs the rounds; declared first, so it outlives every scheduler of the test.
            SeededExecutor executor_{TestSupport::K_HOST_RUNTIME_SEED};
            /// @brief The host topology, device set and allocator the schedulers are built on.
            std::shared_ptr<Internal::Execution::RuntimeContext> context_;
    };

    /** @brief Builds a host node that appends its priority to @p order when it runs.
     *  @param order Must outlive the node. */
    sushi_ptr<Node> make_ordered_node(int priority, std::vector<int>& order)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->mode = Node::ExecutionMode::Host;
        node->submits_device_work_ = false;
        node->metadata.priority = priority;
        node->native_work = [&order, priority] { order.push_back(priority); };
        return node;
    }

    /** @brief Returns the steal victims of every worker of @p scheduler that violate locality under @p nodes nodes. */
    std::vector<std::string> locality_violations(const TaskScheduler& scheduler, const std::vector<int>& core_to_numa)
    {
        std::vector<std::string> violations;
        for (int worker = 0; worker < static_cast<int>(scheduler.worker_count()); ++worker)
        {
            const int my_node = core_to_numa[static_cast<std::size_t>(worker)];
            bool seen_remote = false;
            for (const int victim : scheduler.steal_victim_order(worker))
            {
                const bool is_local = core_to_numa[static_cast<std::size_t>(victim)] == my_node;
                if (!is_local)
                    seen_remote = true;
                else if (seen_remote)
                    violations.push_back("worker " + std::to_string(worker) + ": local victim " +
                                         std::to_string(victim) + " follows a remote victim");
            }
        }
        return violations;
    }

    /** @brief Returns the sorted steal victims of each worker of @p scheduler. */
    std::vector<std::vector<int>> sorted_victims_of_every_worker(const TaskScheduler& scheduler)
    {
        std::vector<std::vector<int>> all;
        for (int worker = 0; worker < static_cast<int>(scheduler.worker_count()); ++worker)
        {
            std::vector<int> victims = scheduler.steal_victim_order(worker);
            std::sort(victims.begin(), victims.end());
            all.push_back(victims);
        }
        return all;
    }
} // namespace

/** @brief Runs a two-worker scheduler stepped by a seeded executor over two in-memory entries; see README.md. */
class PlacementScheduler : public ::testing::Test
{
    protected:
        PlacementScheduler()
            : hardware_(host_entries(2), {}, 1),
              scheduler_(hardware_.make(WorkerPoolSettings{2, 0, PinPolicy::Float}, executor_))
        {
            scheduler_->start();
            scheduler_->arm_for_execution();
        }

        ~PlacementScheduler() override
        {
            scheduler_->stop();
        }

        /**
         * @brief Runs @p node once and returns the entry whose queue it was handed.
         * @param handed The slot the node's work records into.
         * @return The entry's index, or K_NO_DEVICE when the node's work did not run.
         */
        std::size_t dispatched_device(Node& node, std::optional<sycl::queue>& handed)
        {
            handed.reset();
            scheduler_->submit(&node);
            while (executor_.run_one())
            {
            }
            scheduler_->wait_quiescent();

            if (!handed)
                return K_NO_DEVICE;
            for (std::size_t index = 0; index < hardware_.devices().count(); ++index)
                if (hardware_.devices().queue(index) == *handed)
                    return index;
            return K_NO_DEVICE;
        }

        /** @brief Runs @p node @p steps times and returns the entry it was handed on each step. */
        std::vector<std::size_t> dispatched_devices(Node& node, std::optional<sycl::queue>& handed, int steps)
        {
            std::vector<std::size_t> entries;
            for (int step = 0; step < steps; ++step)
                entries.push_back(dispatched_device(node, handed));
            return entries;
        }

        /// @brief Runs the rounds; declared first, so it outlives the scheduler.
        SeededExecutor executor_{TestSupport::K_HOST_RUNTIME_SEED};
        /// @brief Two entries on NUMA node 0, each with its own host queue.
        Hardware hardware_;
        /// @brief The scheduler under test, started and armed.
        std::unique_ptr<TaskScheduler> scheduler_;
};

/** @brief The placement cases that fail before a queue is asked for. */
class Small_NodePlacement : public PlacementScheduler
{
};

/** @brief The placement cases that reach the queue an entry hands a node, the queue-building path. */
class Medium_NodePlacement : public PlacementScheduler
{
};

/** @brief Tests that a node placed on an entry is handed that entry's queue. */
TEST_F(Medium_NodePlacement, APlacedNodeIsHandedTheQueueOfItsDevice)
{
    // The control proves the two entries can be told apart by their queues.
    ASSERT_FALSE(hardware_.devices().queue(0) == hardware_.devices().queue(1));
    std::optional<sycl::queue> handed;
    const sushi_ptr<Node> placed = make_recording_node(handed);
    placed->place_on(1);

    EXPECT_EQ(dispatched_device(*placed, handed), 1u);
}

/** @brief Tests that a placement past the device set fails the run, naming the node, the index and the device count. */
TEST_F(Small_NodePlacement, APlacementPastTheDeviceSetFailsTheRun)
{
    std::optional<sycl::queue> handed;
    const sushi_ptr<Node> node = make_recording_node(handed);
    node->metadata.name = "misplaced";
    node->place_on(2);

    EXPECT_EQ(dispatched_device(*node, handed), K_NO_DEVICE);
    ASSERT_TRUE(scheduler_->run_failed());

    const std::optional<SushiRuntime::Error> error = scheduler_->run_error();
    ASSERT_TRUE(error.has_value());
    const std::string& message = error->message;
    EXPECT_EQ(error->code, SushiRuntime::ErrorCode::InvalidGraph) << message;
    EXPECT_NE(message.find("node 'misplaced'"), std::string::npos) << message;
    EXPECT_NE(message.find("device 2"), std::string::npos) << message;
    EXPECT_NE(message.find("2 device(s)"), std::string::npos) << message;
}

/** @brief Runs a two-worker scheduler stepped by a seeded executor, with an in-memory coordinator; see README.md. */
class Small_OffloadSeam : public ::testing::Test
{
    protected:
        Small_OffloadSeam()
            : scheduler_(stepped_.make(2))
        {
            scheduler_->set_offload_coordinator(&coordinator_);
            scheduler_->start();
            scheduler_->arm_for_execution();
        }

        ~Small_OffloadSeam() override
        {
            scheduler_->stop();
        }

        /** @brief Submits @p node, runs the rounds it posts and returns once the pool has reaped it. */
        void run(Node& node)
        {
            scheduler_->submit(&node);
            stepped_.settle();
            scheduler_->wait_quiescent();
        }

        /** @brief Runs one offloadable node on a healthy run, which the coordinator is offered. */
        void run_a_healthy_offer(std::atomic<int>& runs)
        {
            const sushi_ptr<Node> healthy = make_offloadable_node(runs);
            run(*healthy);
        }

        /** @brief Runs one counting node on a healthy run, which the coordinator is told of. */
        void run_an_executed_node(std::atomic<int>& runs)
        {
            const sushi_ptr<Node> executed = make_counting_node(runs);
            run(*executed);
        }

        /// @brief The executor and the host parts; declared first, so they outlive the scheduler.
        SteppedScheduler stepped_;
        /// @brief Declared before the scheduler, which keeps its address until stop().
        Internal::Graph::InMemoryOffloadCoordinator coordinator_;
        /// @brief The scheduler under test, started and armed; the host nodes of these tests use no device.
        std::unique_ptr<TaskScheduler> scheduler_;
};

/** @brief Tests that a healthy run offers an offloadable node to the coordinator. */
TEST_F(Small_OffloadSeam, AHealthyRunOffersAnOffloadableNode)
{
    std::atomic<int> runs{0};

    run_a_healthy_offer(runs);

    EXPECT_EQ(coordinator_.offered().size(), 1u);
    EXPECT_EQ(runs.load(), 1);
}

/** @brief Tests that a cancelled run offers no node to the coordinator. */
TEST_F(Small_OffloadSeam, ACancelledRunOffersNoNode)
{
    std::atomic<int> runs{0};
    run_a_healthy_offer(runs);
    ASSERT_EQ(coordinator_.offered().size(), 1u) << "the control: a healthy run offers";
    const sushi_ptr<Node> cancelled = make_offloadable_node(runs);
    scheduler_->request_cancellation();

    run(*cancelled);
    scheduler_->reset_cancellation();

    EXPECT_EQ(coordinator_.offered().size(), 1u) << "a cancelled run offered a node";
    EXPECT_EQ(runs.load(), 1) << "a cancelled run executed a node";
}

/** @brief Tests that a failed run offers no node to the coordinator. */
TEST_F(Small_OffloadSeam, AFailedRunOffersNoNode)
{
    std::atomic<int> runs{0};
    run_a_healthy_offer(runs);
    ASSERT_EQ(coordinator_.offered().size(), 1u) << "the control: a healthy run offers";
    const sushi_ptr<Node> thrower = make_throwing_node();
    run(*thrower);
    ASSERT_TRUE(scheduler_->run_failed());
    const sushi_ptr<Node> after_failure = make_offloadable_node(runs);

    run(*after_failure);

    EXPECT_EQ(coordinator_.offered().size(), 1u) << "a failed run offered a node";
    EXPECT_EQ(runs.load(), 1) << "a failed run executed a node";
}

/** @brief Tests that a node a cancelled run skipped is not reported as completed. */
TEST_F(Small_OffloadSeam, ANodeSkippedByACancelledRunIsNotReportedAsCompleted)
{
    std::atomic<int> runs{0};
    run_an_executed_node(runs);
    ASSERT_EQ(coordinator_.local_completions().size(), 1u) << "the control: an executed node is reported";
    const sushi_ptr<Node> cancelled = make_counting_node(runs);
    scheduler_->request_cancellation();

    run(*cancelled);
    scheduler_->reset_cancellation();

    EXPECT_EQ(coordinator_.local_completions().size(), 1u) << "a node skipped by a cancelled run was reported";
    EXPECT_EQ(runs.load(), 1);
}

/** @brief Tests that a node disabled for the step is not reported as completed. */
TEST_F(Small_OffloadSeam, ADisabledNodeIsNotReportedAsCompleted)
{
    std::atomic<int> runs{0};
    run_an_executed_node(runs);
    ASSERT_EQ(coordinator_.local_completions().size(), 1u) << "the control: an executed node is reported";
    const sushi_ptr<Node> disabled = make_counting_node(runs);
    disabled->bindings_ = std::make_shared<SushiRuntime::Internal::Graph::LateBindings>();
    disabled->bindings_->enabled.store(false, std::memory_order_relaxed);

    run(*disabled);

    EXPECT_EQ(coordinator_.local_completions().size(), 1u) << "a node disabled for the step was reported";
    EXPECT_EQ(runs.load(), 1);
}

/** @brief Tests that a node whose work threw is not reported as completed. */
TEST_F(Small_OffloadSeam, ANodeWhoseWorkThrewIsNotReportedAsCompleted)
{
    std::atomic<int> runs{0};
    run_an_executed_node(runs);
    ASSERT_EQ(coordinator_.local_completions().size(), 1u) << "the control: an executed node is reported";
    const sushi_ptr<Node> thrower = make_throwing_node();

    run(*thrower);

    ASSERT_TRUE(scheduler_->run_failed());
    EXPECT_EQ(coordinator_.local_completions().size(), 1u) << "a node whose work threw was reported";
}

/** @brief Tests that an offer the coordinator declined is not counted as offloaded. */
TEST_F(Small_OffloadSeam, ADeclinedOfferIsNotCounted)
{
    std::atomic<int> runs{0};
    ASSERT_EQ(scheduler_->offloaded_task_count(), 0u);
    const sushi_ptr<Node> declined = make_offloadable_node(runs);

    run(*declined);

    EXPECT_EQ(coordinator_.offered().size(), 1u);
    EXPECT_EQ(scheduler_->offloaded_task_count(), 0u) << "a declined offer was counted";
    EXPECT_EQ(runs.load(), 1);
}

/** @brief Tests that an offer the coordinator took is counted as offloaded and not run by the pool. */
TEST_F(Small_OffloadSeam, AnAcceptedOfferIsCounted)
{
    std::atomic<int> runs{0};
    coordinator_.set_accepting(true);
    const sushi_ptr<Node> accepted = make_offloadable_node(runs);

    run(*accepted);

    ASSERT_EQ(coordinator_.accepted().size(), 1u);
    EXPECT_EQ(coordinator_.accepted()[0], accepted.get());
    EXPECT_EQ(scheduler_->offloaded_task_count(), 1u);
    EXPECT_EQ(runs.load(), 0) << "the pool ran a node the coordinator took";
    // The coordinator's reference goes back the way a finished remote node returns.
    scheduler_->complete_remote(*accepted);
}

/** @brief Tests that a node the coordinator finished remotely stays counted as offloaded. */
TEST_F(Small_OffloadSeam, ACompletedRemoteNodeStaysCounted)
{
    std::atomic<int> runs{0};
    coordinator_.set_accepting(true);
    const sushi_ptr<Node> accepted = make_offloadable_node(runs);
    run(*accepted);

    scheduler_->complete_remote(*accepted);

    EXPECT_EQ(scheduler_->offloaded_task_count(), 1u);
}

/** @brief Tests that a run whose only task is out at a worker ends after that task has returned. */
TEST_F(Small_OffloadSeam, Regression_ARunDoesNotEndWhileANodeIsOut)
{
    std::atomic<int> runs{0};
    int ends = 0;
    scheduler_->set_drain_call(&count_run_end, &ends);
    coordinator_.set_accepting(true);
    const sushi_ptr<Node> remote = make_offloadable_node(runs);
    const sushi_ptr<Node> last = make_closing_node(*scheduler_);
    remote->add_successor(last.get());
    last->region.intra_in_degree = 1;
    last->arm_in_degree();

    run(*remote);
    const int while_out = ends;
    scheduler_->complete_remote(*remote);
    stepped_.settle();

    ASSERT_EQ(coordinator_.accepted().size(), 1u);
    EXPECT_EQ(while_out, 0) << "the run ended while its node was out";
    EXPECT_EQ(ends, 1);
}

/** @brief Tests that a failed part ends its node and the run, and skips what waits for the node. */
TEST_F(Small_OffloadSeam, AFailedPartEndsItsNodeAndTheRun)
{
    std::atomic<int> runs{0};
    const sushi_ptr<Node> cut = make_counting_node(runs);
    const sushi_ptr<Node> successor = make_counting_node(runs);
    cut->add_successor(successor.get());
    successor->region.intra_in_degree = 1;
    successor->arm_in_degree();
    // The part's share is the last one; the reference is the one its runner took.
    cut->split_progress.open();
    cut->add_ref();

    scheduler_->fail_part(*cut, SushiRuntime::Error{SushiRuntime::ErrorCode::DeviceLost, "torn"});
    stepped_.settle();
    scheduler_->wait_quiescent();

    ASSERT_TRUE(scheduler_->run_failed());
    EXPECT_EQ(scheduler_->run_error()->message, "torn");
    EXPECT_EQ(runs.load(), 0) << "a node of the ended run executed";
    EXPECT_EQ(coordinator_.local_completions(), std::vector<Node*>{cut.get()});
    EXPECT_EQ(cut->ref_count(), 1) << "the runner's reference was not released";
}

/** @brief Tests that a failed part leaves its node to the shares still out. */
TEST_F(Small_OffloadSeam, AFailedPartLeavesTheNodeToItsOtherShares)
{
    std::atomic<int> runs{0};
    const sushi_ptr<Node> cut = make_counting_node(runs);
    cut->split_progress.open();
    cut->split_progress.add_remote();
    cut->add_ref();

    scheduler_->fail_part(*cut, SushiRuntime::Error{SushiRuntime::ErrorCode::DeviceLost, "torn"});

    EXPECT_TRUE(scheduler_->run_failed());
    EXPECT_TRUE(coordinator_.local_completions().empty());
    EXPECT_TRUE(cut->split_progress.arrive()) << "the node's other share is no longer the last";
}

/** @brief Runs a pool of one worker, which each test finds in a pause that only a wake ends. */
class Medium_PausedPool : public ::testing::Test
{
    protected:
        Medium_PausedPool()
            : hardware_(hardware_without_devices({}, 1)),
              scheduler_(hardware_->make(WorkerPoolSettings{1, 0, PinPolicy::Float}))
        {
            scheduler_->set_idle_pause(&pause_);
            scheduler_->start();
            scheduler_->arm_for_execution();
            pause_.wait_for_pauses(1);
        }

        ~Medium_PausedPool() override
        {
            scheduler_->stop();
        }

        /// @brief How long a woken worker may take.
        static constexpr std::chrono::seconds K_DEADLINE{5};
        /// @brief The pause of the worker; declared first, so it outlives the scheduler.
        Internal::Scheduler::ManualIdlePause pause_;
        /// @brief The parts the scheduler is built on; no node of these tests asks for a device.
        std::unique_ptr<Hardware> hardware_;
        /// @brief The scheduler under test, started and armed.
        std::unique_ptr<TaskScheduler> scheduler_;
};

/** @brief Tests that the end of a node that ran elsewhere wakes the worker for its successor. */
TEST_F(Medium_PausedPool, Regression_TheEndOfARemoteNodeWaitsForNoPause)
{
    std::atomic<int> runs{0};
    std::promise<void> ran;
    const sushi_ptr<Node> remote = make_counting_node(runs);
    const sushi_ptr<Node> successor = make_announcing_node(ran);
    remote->add_successor(successor.get());
    successor->region.intra_in_degree = 1;
    successor->arm_in_degree();
    // The reference is the one a coordinator holds from its accepted offer on.
    remote->add_ref();

    scheduler_->complete_remote(*remote);
    const std::future_status released = ran.get_future().wait_for(K_DEADLINE);
    // The nodes write into this frame, so the pool ends first.
    scheduler_->stop();

    EXPECT_EQ(released, std::future_status::ready);
    EXPECT_EQ(runs.load(), 0) << "the pool ran the node that had run elsewhere";
}

/** @brief Tests that the roots of a local run wake no paused worker. */
TEST_F(Medium_PausedPool, ABatchOfRootsEndsNoPause)
{
    std::atomic<int> runs{0};
    const sushi_ptr<Node> root = make_counting_node(runs);

    scheduler_->submit_batch({root.get()});
    const std::size_t wakes = pause_.wakes();
    // The node writes into this frame, so the pool ends first.
    scheduler_->stop();

    EXPECT_EQ(wakes, 0u);
    EXPECT_EQ(runs.load(), 1) << "stop() dropped the root";
}

/** @brief Tests that stopping the pool ends the pause of its worker. */
TEST_F(Medium_PausedPool, StoppingThePoolEndsThePause)
{
    const std::future<void> stopped =
        std::async(std::launch::async, [this] { scheduler_->stop(); });

    EXPECT_EQ(stopped.wait_for(K_DEADLINE), std::future_status::ready);
}

/** @brief Tests that the scheduler runs exactly the tasks submitted. */
TEST(Medium_SchedulerIntegration, ExecutesExactlySubmitted)
{
    const auto ctx_owner = SushiRuntime::Test::make_context();
    Internal::Execution::RuntimeContext& ctx = *ctx_owner;
    TaskScheduler scheduler = SushiRuntime::Test::make_scheduler(ctx);
    std::atomic<size_t> executed{0};
    constexpr size_t TOTAL = 2000;
    scheduler.start();
    scheduler.arm_for_execution();

    submit_counters(scheduler, executed, TOTAL);
    scheduler.wait_quiescent();
    scheduler.stop();

    EXPECT_EQ(executed.load(), TOTAL);
}

/** @brief Tests that stop right after submit drains every submitted task, though no round ran before it. */
TEST(Small_TaskScheduler, AbruptStopDrains)
{
    SteppedScheduler stepped;
    const auto scheduler = stepped.make(2);
    std::atomic<int> ran{0};
    const std::vector<sushi_ptr<Node>> nodes = counting_nodes(ran, 1000);
    scheduler->start();
    scheduler->arm_for_execution();
    submit_all(*scheduler, nodes);

    scheduler->stop();

    EXPECT_EQ(ran.load(), 1000) << "stop() dropped a submitted task";
}

/** @brief Tests that a worker count of 0 asks for one worker per logical core. */
TEST(Medium_TaskScheduler, AWorkerCountOfZeroAsksForOneWorkerPerLogicalCore)
{
    const std::unique_ptr<Hardware> hardware = hardware_without_devices({}, 1);
    const std::size_t cores = std::max<std::size_t>(std::thread::hardware_concurrency(), 1);

    const auto scheduler = hardware->make(WorkerPoolSettings{0, 0, PinPolicy::Float});

    EXPECT_EQ(scheduler->worker_count(), std::min(cores, K_MAX_WORKER_THREADS));
}

/** @brief Tests that, on a topology split over two NUMA nodes, same-node steal victims precede remote ones. */
TEST(Small_NumaStealTest, LocalVictimsPrecedeRemote)
{
    constexpr int NODES = 2;
    const std::vector<int> core_to_numa = cores_alternating_over(K_MAX_WORKER_THREADS, NODES);
    const std::unique_ptr<Hardware> hardware = hardware_without_devices(core_to_numa, NODES);

    // Construction only: the workers are not started.
    const auto scheduler = hardware->make(WorkerPoolSettings{0, 0, PinPolicy::Pin});

    EXPECT_TRUE(locality_violations(*scheduler, core_to_numa).empty());
}

/** @brief Tests that a flat topology gives each worker every other worker as a steal victim, once. */
TEST(Small_NumaStealTest, FlatTopologyKeepsAllVictims)
{
    const std::unique_ptr<Hardware> hardware = hardware_without_devices({}, 1);

    const auto scheduler = hardware->make(WorkerPoolSettings{4, 0, PinPolicy::Float});

    const std::vector<std::vector<int>> expected{{1, 2, 3}, {0, 2, 3}, {0, 1, 3}, {0, 1, 2}};
    EXPECT_EQ(sorted_victims_of_every_worker(*scheduler), expected);
}

/** @brief Tests that a request past the largest pool is cut to it. */
TEST(Medium_TaskScheduler, ARequestPastTheLargestPoolIsCutToIt)
{
    const std::unique_ptr<Hardware> hardware = hardware_without_devices({}, 1);

    const auto scheduler = hardware->make(WorkerPoolSettings{K_MAX_WORKER_THREADS + 5, 0, PinPolicy::Float});

    EXPECT_EQ(scheduler->worker_count(), K_MAX_WORKER_THREADS);
}

/** @brief Tests that a cut request is logged at Warn, naming the requested count and the maximum. */
TEST(Medium_TaskScheduler, ACutRequestIsLoggedAtWarnNamingBothCounts)
{
    TestRunner::LogCapture capture;
    const std::unique_ptr<Hardware> hardware = hardware_without_devices({}, 1);

    const auto scheduler = hardware->make(WorkerPoolSettings{K_MAX_WORKER_THREADS + 5, 0, PinPolicy::Float});

    const auto records = capture.records();
    ASSERT_EQ(records.size(), 1u);
    EXPECT_EQ(records[0].level, SushiLog::LogLevel::Warn);
    EXPECT_EQ(records[0].module, "scheduler");
    EXPECT_NE(records[0].message.find(std::to_string(K_MAX_WORKER_THREADS + 5)), std::string::npos)
        << "the line names the requested count: " << records[0].message;
    EXPECT_NE(records[0].message.find(std::to_string(K_MAX_WORKER_THREADS)), std::string::npos)
        << "and the maximum: " << records[0].message;
}

/** @brief Tests that a request inside the limits logs no warning about the count. */
TEST(Small_TaskScheduler, AWorkerCountInsideTheLimitsLogsNoWarning)
{
    TestRunner::LogCapture capture;
    const std::unique_ptr<Hardware> hardware = hardware_without_devices({}, 1);

    const auto scheduler = hardware->make(WorkerPoolSettings{2, 0, PinPolicy::Float});

    EXPECT_EQ(scheduler->worker_count(), 2u);
    EXPECT_EQ(capture.count_at(SushiLog::LogLevel::Warn), 0u);
}

/** @brief Tests that a pinned worker whose core the topology does not list is mapped to NUMA node 0, and says so. */
TEST(Small_TaskScheduler, APinnedWorkerWhoseCoreHasNoNumaNodeIsLogged)
{
    TestRunner::LogCapture capture(K_SUSHIRUNTIME_LOG_PROJECT, SushiLog::LogLevel::Debug);
    const std::unique_ptr<Hardware> hardware = hardware_without_devices({}, 1);

    const auto scheduler = hardware->make(WorkerPoolSettings{2, 0, PinPolicy::Pin});

    // The pool clamps a pinned range on a machine with fewer cores, so the lines follow the workers it kept.
    EXPECT_EQ(count_lines(capture, SushiLog::LogLevel::Debug, "scheduler", "NUMA node 0"), scheduler->worker_count())
        << "one line per pinned worker the core map does not cover";
}

/** @brief Tests that a floating pool has no core to map and logs no such line. */
TEST(Small_TaskScheduler, AFloatingPoolLogsNoCoreMapLine)
{
    TestRunner::LogCapture capture(K_SUSHIRUNTIME_LOG_PROJECT, SushiLog::LogLevel::Debug);
    const std::unique_ptr<Hardware> hardware = hardware_without_devices({}, 1);

    const auto scheduler = hardware->make(WorkerPoolSettings{2, 0, PinPolicy::Float});

    ASSERT_TRUE(capture.has_message(SushiLog::LogLevel::Info, "unpinned workers")) << "the sink saw the constructor";
    EXPECT_EQ(count_lines(capture, SushiLog::LogLevel::Debug, "scheduler", "NUMA node 0"), 0u);
}

/** @brief Tests that a cancelled run logs one INFO that names the number of tasks it skipped. */
TEST(Small_TaskSchedulerCancel, LogsTheTasksASkippedRunLeftUnrun)
{
    TestRunner::LogCapture capture(K_SUSHIRUNTIME_LOG_PROJECT, SushiLog::LogLevel::Info);
    SteppedScheduler stepped;
    const auto scheduler = stepped.make(2);
    scheduler->start();
    scheduler->arm_for_execution();
    scheduler->request_cancellation();
    std::atomic<int> ran{0};
    const std::vector<sushi_ptr<Node>> nodes = counting_nodes(ran, 5);

    submit_all(*scheduler, nodes);
    stepped.settle();
    scheduler->wait_quiescent();
    scheduler->disarm();
    scheduler->stop();

    EXPECT_EQ(ran.load(), 0) << "a cancelled run executes no task";
    EXPECT_EQ(count_lines(capture, SushiLog::LogLevel::Info, "scheduler", "5 tasks were skipped"), 1u)
        << "exactly one line names how many tasks the cancel left unrun";
}

/** @brief Tests that the scheduler's signal follows a request and a reset of the cancellation. */
TEST(Small_TaskSchedulerCancel, TheCancelSignalFollowsARequestAndAReset)
{
    SteppedScheduler stepped;
    const auto scheduler = stepped.make(1);
    const SushiRuntime::Detail::CancelSignal& signal = scheduler->cancel_signal();
    ASSERT_FALSE(signal.is_cancelled()) << "the control: a new scheduler is not cancelled";

    scheduler->request_cancellation();
    const bool after_request = signal.is_cancelled();
    scheduler->reset_cancellation();

    EXPECT_TRUE(after_request);
    EXPECT_FALSE(signal.is_cancelled());
}

/** @brief Tests that a run nobody cancelled logs no skip line. */
TEST(Small_TaskSchedulerCancel, ARunNobodyCancelledLogsNoSkipLine)
{
    TestRunner::LogCapture capture(K_SUSHIRUNTIME_LOG_PROJECT, SushiLog::LogLevel::Info);
    SteppedScheduler stepped;
    const auto scheduler = stepped.make(2);
    scheduler->start();
    scheduler->arm_for_execution();
    std::atomic<int> ran{0};
    const std::vector<sushi_ptr<Node>> nodes = counting_nodes(ran, 1);

    submit_all(*scheduler, nodes);
    stepped.settle();
    scheduler->wait_quiescent();
    scheduler->disarm();
    scheduler->stop();

    EXPECT_EQ(ran.load(), 1);
    ASSERT_TRUE(capture.has_message(SushiLog::LogLevel::Info, "unpinned workers")) << "the sink saw the pool";
    EXPECT_EQ(count_lines(capture, SushiLog::LogLevel::Info, "scheduler", "were skipped"), 0u);
}

/**
 * @brief Tests that a priority node submitted last runs first on one worker.
 *
 * The nodes are queued before the pool starts, so the order is the scheduler's choice alone.
 */
TEST(Small_TaskScheduler, ALateHighPriorityNodeRunsFirstOnOneWorker)
{
    SteppedScheduler stepped;
    const auto scheduler = stepped.make(1);
    std::vector<int> order;
    std::vector<sushi_ptr<Node>> nodes;
    for (int index = 0; index < 50; ++index)
        nodes.push_back(make_ordered_node(0, order));
    nodes.push_back(make_ordered_node(100, order));
    scheduler->arm_for_execution();
    submit_all(*scheduler, nodes);

    scheduler->start();
    stepped.settle();
    scheduler->wait_quiescent();
    scheduler->stop();

    ASSERT_EQ(order.size(), 51u);
    EXPECT_EQ(order.front(), 100);
}

namespace
{
    /** @brief The kernel nodes the stop-right-after-submit row submits at once. */
    constexpr int K_FUNNEL_BURST = 200;

    /** @brief Builds a kernel node whose command group is a host task that adds one to @p runs.
     *  @param runs Must outlive the node. */
    sushi_ptr<Node> make_counting_kernel_node(std::atomic<int>& runs)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->work = [&runs](sycl::handler& handler)
        {
            SushiRuntime::Detail::enqueue_host_task(handler, [&runs] { runs.fetch_add(1, std::memory_order_relaxed); });
        };
        return node;
    }

    /** @brief Builds a kernel node named @p name whose command group throws, which fails the submission. */
    sushi_ptr<Node> make_throwing_kernel_node(const char* name)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->metadata.name = name;
        node->work = [](sycl::handler&) { throw std::runtime_error("funnel test failure"); };
        return node;
    }

    /** @brief Builds a host node named @p name whose checked body returns AllocationFailed. */
    sushi_ptr<Node> make_refusing_host_node(const char* name)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->metadata.name = name;
        node->mode = Node::ExecutionMode::Host;
        node->checked_host_work = [](sycl::queue&, const std::vector<sycl::event>&)
            -> SushiRuntime::Result<sycl::event>
        {
            return SushiRuntime::make_error(
                SushiRuntime::Error{SushiRuntime::ErrorCode::AllocationFailed, "no room"});
        };
        return node;
    }

    /** @brief Builds @p count counting kernel nodes that add to @p runs. */
    std::vector<sushi_ptr<Node>> counting_kernel_nodes(std::atomic<int>& runs, int count)
    {
        std::vector<sushi_ptr<Node>> nodes;
        for (int index = 0; index < count; ++index)
            nodes.push_back(make_counting_kernel_node(runs));
        return nodes;
    }

    /** @brief The records the full-ring row pushes at once: four times the funnel's record ring. */
    constexpr int K_FUNNEL_FLOOD = 4096;

    /**
     * @brief Builds a kernel node whose command group notes its submitting thread and adds one to @p runs.
     * @param runs,threads Must outlive the node.
     */
    sushi_ptr<Node> make_noting_kernel_node(std::atomic<int>& runs, SubmittingThreads& threads)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->work = [&runs, &threads](sycl::handler& handler)
        {
            threads.note();
            SushiRuntime::Detail::enqueue_host_task(handler, [&runs] { runs.fetch_add(1, std::memory_order_relaxed); });
        };
        return node;
    }

    /**
     * @brief Builds a HOST node whose body notes its thread and submits device work that adds one to @p runs.
     * @param runs,threads Must outlive the node.
     */
    sushi_ptr<Node> make_device_submitting_host_node(std::atomic<int>& runs, SubmittingThreads& threads)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->metadata.name = "host body";
        node->mode = Node::ExecutionMode::Host;
        node->host_work = [&runs, &threads](sycl::queue& queue, const std::vector<sycl::event>& dependencies)
        {
            threads.note();
            return queue.submit([&](sycl::handler& handler)
            {
                handler.depends_on(dependencies);
                SushiRuntime::Detail::enqueue_host_task(handler,
                                                        [&runs] { runs.fetch_add(1, std::memory_order_relaxed); });
            });
        };
        return node;
    }
} // namespace

/**
 * @brief Runs a two-worker scheduler on threads over one in-memory entry, without (false) and with (true) the
 *        submit funnel; see README.md.
 */
class Medium_TaskSchedulerFunnel : public ::testing::TestWithParam<bool>
{
    protected:
        Medium_TaskSchedulerFunnel() : hardware_(host_entries(1), {}, 1)
        {
        }

        /** @brief Builds, starts and arms the scheduler of the row. */
        void SetUp() override
        {
            WorkerPoolSettings settings{2, 0, PinPolicy::Float};
            settings.submit_funnel = GetParam();
            scheduler_ = hardware_.make(settings);
            scheduler_->start();
            scheduler_->arm_for_execution();
        }

        /** @brief Stops the scheduler; a test that stopped it already stops it again harmlessly. */
        void TearDown() override
        {
            scheduler_->stop();
        }

        /** @brief Submits @p node and returns once the pool has reaped it. */
        void run(Node& node)
        {
            scheduler_->submit(&node);
            scheduler_->wait_quiescent();
        }

        /** @brief Returns the funnelled count a row expects after @p nodes kernel nodes reached a queue. */
        std::uint64_t funnelled_of_row(std::uint64_t nodes) const
        {
            return GetParam() ? nodes : 0u;
        }

        /// @brief One in-memory entry on NUMA node 0.
        Hardware hardware_;
        /// @brief The scheduler under test, started and armed by SetUp().
        std::unique_ptr<TaskScheduler> scheduler_;
};

/** @brief Tests that a kernel node runs once, and is counted as funnelled only when the funnel is on. */
TEST_P(Medium_TaskSchedulerFunnel, AKernelNodeRunsOnceAndIsCountedOnlyWhenFunnelled)
{
    std::atomic<int> runs{0};
    const sushi_ptr<Node> node = make_counting_kernel_node(runs);

    run(*node);

    EXPECT_EQ(runs.load(), 1);
    EXPECT_EQ(scheduler_->funnelled_task_count(), funnelled_of_row(1));
}

/** @brief Tests that a cancelled run submits no kernel node, with or without the funnel. */
TEST_P(Medium_TaskSchedulerFunnel, ACancelledRunSubmitsNoKernelNode)
{
    std::atomic<int> runs{0};
    const sushi_ptr<Node> node = make_counting_kernel_node(runs);
    scheduler_->request_cancellation();

    run(*node);
    scheduler_->reset_cancellation();

    EXPECT_EQ(runs.load(), 0);
    EXPECT_EQ(scheduler_->funnelled_task_count(), 0u);
}

/** @brief Tests that a kernel node disabled for the step is submitted nowhere, with or without the funnel. */
TEST_P(Medium_TaskSchedulerFunnel, ADisabledKernelNodeIsSubmittedNowhere)
{
    std::atomic<int> runs{0};
    const sushi_ptr<Node> node = make_counting_kernel_node(runs);
    node->bindings_ = std::make_shared<SushiRuntime::Internal::Graph::LateBindings>();
    node->bindings_->enabled.store(false, std::memory_order_relaxed);

    run(*node);

    EXPECT_EQ(runs.load(), 0);
    EXPECT_EQ(scheduler_->funnelled_task_count(), 0u);
}

/** @brief Tests that a submission that throws fails the run with the node's name, wherever it was submitted. */
TEST_P(Medium_TaskSchedulerFunnel, AThrowingSubmissionFailsTheRunNamingTheNode)
{
    const sushi_ptr<Node> node = make_throwing_kernel_node("refused");

    run(*node);

    ASSERT_TRUE(scheduler_->run_failed());
    const std::optional<SushiRuntime::Error> error = scheduler_->run_error();
    ASSERT_TRUE(error.has_value());
    EXPECT_NE(error->message.find("node 'refused'"), std::string::npos) << error->message;
}

/** @brief Tests that a host body that returns AllocationFailed fails the run with that code, with no throw. */
TEST_P(Medium_TaskSchedulerFunnel, ACheckedHostBodyThatFailsFailsTheRunWithItsCode)
{
    const sushi_ptr<Node> node = make_refusing_host_node("planned");

    run(*node);

    ASSERT_TRUE(scheduler_->run_failed());
    const std::optional<SushiRuntime::Error> error = scheduler_->run_error();
    ASSERT_TRUE(error.has_value());
    EXPECT_EQ(error->code, SushiRuntime::ErrorCode::AllocationFailed) << error->message;
    EXPECT_NE(error->message.find("node 'planned'"), std::string::npos) << error->message;
}

/** @brief Tests that a kernel node submitted after a failed submission of the same run is skipped. */
TEST_P(Medium_TaskSchedulerFunnel, AKernelNodeAfterAFailedSubmissionIsSkipped)
{
    std::atomic<int> runs{0};
    const sushi_ptr<Node> thrower = make_throwing_kernel_node("refused");
    run(*thrower);
    ASSERT_TRUE(scheduler_->run_failed());
    const sushi_ptr<Node> after_failure = make_counting_kernel_node(runs);

    run(*after_failure);

    EXPECT_EQ(runs.load(), 0);
    EXPECT_EQ(scheduler_->funnelled_task_count(), funnelled_of_row(1));
}

/** @brief Tests that after a failure only a node marked runs_on_abort still runs its body. */
TEST_P(Medium_TaskSchedulerFunnel, ANodeMarkedToRunOnAbortRunsAfterAFailureAndAnUnmarkedOneIsSkipped)
{
    std::atomic<int> runs{0};
    const auto counting_host_node = [&runs](bool runs_on_abort)
    {
        sushi_ptr<Node> node = make_sushi<Node>();
        node->mode = Node::ExecutionMode::Host;
        node->runs_on_abort = runs_on_abort;
        node->checked_host_work = [&runs](sycl::queue&, const std::vector<sycl::event>&)
            -> SushiRuntime::Result<sycl::event>
        {
            runs.fetch_add(1, std::memory_order_relaxed);
            return sycl::event{};
        };
        return node;
    };
    const sushi_ptr<Node> refused = make_refusing_host_node("refused");
    run(*refused);
    ASSERT_TRUE(scheduler_->run_failed());
    const sushi_ptr<Node> skipped = counting_host_node(false);
    const sushi_ptr<Node> release = counting_host_node(true);

    run(*skipped);
    EXPECT_EQ(runs.load(), 0);
    run(*release);

    EXPECT_EQ(runs.load(), 1);
}

/** @brief Tests that stop() ends a pool whose funnel has gone idle after its run was disarmed. */
TEST_P(Medium_TaskSchedulerFunnel, StopEndsAPoolWhoseFunnelIsIdle)
{
    std::atomic<int> runs{0};
    const sushi_ptr<Node> node = make_counting_kernel_node(runs);
    run(*node);
    scheduler_->disarm();

    scheduler_->stop();

    EXPECT_EQ(runs.load(), 1);
    EXPECT_EQ(scheduler_->funnelled_task_count(), funnelled_of_row(1));
}

/** @brief Tests that stop() right after a burst of submissions runs every kernel node, through the funnel when on. */
TEST_P(Medium_TaskSchedulerFunnel, StopRightAfterSubmitRunsEveryKernelNode)
{
    std::atomic<int> runs{0};
    const std::vector<sushi_ptr<Node>> nodes = counting_kernel_nodes(runs, K_FUNNEL_BURST);
    submit_all(*scheduler_, nodes);

    scheduler_->stop();

    EXPECT_EQ(runs.load(), K_FUNNEL_BURST);
    EXPECT_EQ(scheduler_->funnelled_task_count(), funnelled_of_row(K_FUNNEL_BURST));
}

/**
 * @brief Tests that HOST nodes that submit device work and kernel nodes all submit from the funnel thread when it
 *        is on, and run the same work either way.
 */
TEST_P(Medium_TaskSchedulerFunnel, DeviceSubmittingHostNodesSubmitOnlyFromTheFunnelThread)
{
    constexpr int K_EACH = 16;
    std::atomic<int> runs{0};
    SubmittingThreads threads;
    std::vector<sushi_ptr<Node>> nodes;
    for (int index = 0; index < K_EACH; ++index)
    {
        nodes.push_back(make_device_submitting_host_node(runs, threads));
        nodes.push_back(make_noting_kernel_node(runs, threads));
    }

    submit_all(*scheduler_, nodes);
    scheduler_->wait_quiescent();

    EXPECT_EQ(runs.load(), 2 * K_EACH);
    EXPECT_EQ(scheduler_->funnelled_task_count(), funnelled_of_row(2 * K_EACH));
    if (!GetParam())
        return;
    const std::vector<std::thread::id> submitters = threads.ids();
    ASSERT_EQ(submitters.size(), 1u) << "every submission leaves from the one funnel thread of the device";
    EXPECT_NE(submitters.front(), std::this_thread::get_id());
}

/** @brief Tests that a flood of kernel nodes larger than the record ring still submits only from the funnel thread. */
TEST_P(Medium_TaskSchedulerFunnel, AFloodPastTheRecordRingSubmitsOnlyFromTheFunnelThread)
{
    std::atomic<int> runs{0};
    SubmittingThreads threads;
    std::vector<sushi_ptr<Node>> nodes;
    for (int index = 0; index < K_FUNNEL_FLOOD; ++index)
        nodes.push_back(make_noting_kernel_node(runs, threads));

    submit_all(*scheduler_, nodes);
    scheduler_->wait_quiescent();

    EXPECT_EQ(runs.load(), K_FUNNEL_FLOOD);
    EXPECT_EQ(scheduler_->funnelled_task_count(), funnelled_of_row(K_FUNNEL_FLOOD));
    if (GetParam())
        EXPECT_EQ(threads.ids().size(), 1u) << "a full ring keeps the record with the worker, which never submits";
}

INSTANTIATE_TEST_SUITE_P(Rows, Medium_TaskSchedulerFunnel, ::testing::Values(false, true));

/**
 * @brief Tests that a priority node submitted last runs first on a pool of four workers.
 *
 * The nodes are queued before the pool starts, and the rounds run on the test's thread. The first
 * round to run reads the priority queue before its own deque or any steal, whichever worker it is.
 */
TEST(Small_TaskScheduler, ALateHighPriorityNodeRunsFirstOnFourWorkers)
{
    SteppedScheduler stepped;
    const auto scheduler = stepped.make(4);
    std::vector<int> order;
    std::vector<sushi_ptr<Node>> nodes;
    for (int index = 0; index < 50; ++index)
        nodes.push_back(make_ordered_node(0, order));
    nodes.push_back(make_ordered_node(100, order));
    scheduler->arm_for_execution();
    submit_all(*scheduler, nodes);

    scheduler->start();
    stepped.settle();
    scheduler->wait_quiescent();
    scheduler->stop();

    ASSERT_EQ(order.size(), 51u);
    EXPECT_EQ(order.front(), 100);
}

