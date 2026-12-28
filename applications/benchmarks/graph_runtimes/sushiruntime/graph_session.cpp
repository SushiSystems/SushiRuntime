/**************************************************************************/
/* graph_session.cpp                                                      */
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
 * @file graph_session.cpp
 * @brief Implements the creation of a row's runtime and the runs of its graph.
 * @author Mustafa Garip
 */

#include "graph_session.hpp"

#include <vector>

#include <SushiRuntime/api/runtime/advanced_controls.hpp>
#include <SushiRuntime/api/runtime/runtime_config.hpp>
#include <SushiRuntime/machine/device_description.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/machine/replay_lanes.hpp>
#include <SushiRuntime/report/replay_statistics.hpp>

namespace GraphRuntimes
{
    namespace
    {
        /** @brief Returns how the runtime is asked to lay out a replay of kind @p kind. */
        SushiRuntime::ReplayLanes lanes_of(ReplayLayoutKind kind) noexcept
        {
            if (kind == ReplayLayoutKind::OneLane)
                return SushiRuntime::ReplayLanes::Single;
            if (kind == ReplayLayoutKind::EveryEdge)
                return SushiRuntime::ReplayLanes::EveryEdge;
            return SushiRuntime::ReplayLanes::Costed;
        }

        /** @brief Returns the configuration that puts a graph on @p path, on @p device alone. */
        SushiRuntime::RuntimeConfig config_for(RuntimePath path, SushiRuntime::DeviceKind device,
                                               const ReplayChoice& replay)
        {
            SushiRuntime::RuntimeConfig config;
            config.devices.include_cpu = device == SushiRuntime::DeviceKind::CPU;
            config.devices.include_gpu = device == SushiRuntime::DeviceKind::GPU;
            config.devices.include_accelerator = device == SushiRuntime::DeviceKind::Accelerator;
            config.force_scheduler = path == RuntimePath::Scheduler;
            config.replay_lanes = lanes_of(replay.layout.kind);
            config.replay_race = replay.layout.kind == ReplayLayoutKind::Raced;
            config.replay_lane_count =
                replay.layout.kind == ReplayLayoutKind::Lanes ? replay.layout.lanes : 0;
            config.replay_launch_nodes = replay.launch_nodes;
            return config;
        }

        /** @brief Returns the index of the runtime's first device of @p kind, or nothing. */
        std::optional<SushiRuntime::DeviceIndex> first_of(const SushiRuntime::Runtime& runtime,
                                                          SushiRuntime::DeviceKind kind)
        {
            const std::vector<SushiRuntime::DeviceDescription>& devices =
                runtime.advanced().devices();
            for (std::size_t i = 0; i < devices.size(); ++i)
                if (devices[i].kind == kind)
                    return SushiRuntime::DeviceIndex{i};
            return std::nullopt;
        }

        /** @brief Returns the residency a memory kind names. */
        SushiRuntime::Residency residency_of(MemoryKind memory) noexcept
        {
            return memory == MemoryKind::Device ? SushiRuntime::Residency::Device
                                                : SushiRuntime::Residency::Shared;
        }

        /** @brief Returns the name of an execution layer. */
        const char* layer_name(SushiRuntime::ExecutionLayer layer) noexcept
        {
            switch (layer)
            {
                case SushiRuntime::ExecutionLayer::Scheduler:
                    return "scheduler";
                case SushiRuntime::ExecutionLayer::Chain:
                    return "chain";
                case SushiRuntime::ExecutionLayer::Replay:
                    return "replay";
                case SushiRuntime::ExecutionLayer::Host:
                    break;
            }
            return "host";
        }
    } // namespace

    GraphSession::GraphSession(RuntimePath path, MemoryKind memory,
                               SushiRuntime::DeviceKind device, const ReplayChoice& replay)
        : residency_(residency_of(memory))
    {
        SushiRuntime::Result<SushiRuntime::Runtime> created =
            SushiRuntime::Runtime::create(config_for(path, device, replay));
        if (!created)
        {
            fail(created.error().message);
            return;
        }
        const std::optional<SushiRuntime::DeviceIndex> first = first_of(created.value(), device);
        if (!first)
        {
            fail("the runtime drives no device of the kind asked for");
            return;
        }
        device_ = *first;
        runtime_.emplace(std::move(created.value()));
        runtime_->set_rebalancer_enabled(false);
        graph_.emplace(runtime_->graph());
        graph_->allow_replay(path == RuntimePath::Replay);
    }

    bool GraphSession::is_ready() const noexcept
    {
        return graph_.has_value() && failure_.empty();
    }

    SushiRuntime::Graph& GraphSession::graph() noexcept
    {
        return *graph_;
    }

    SampleStatus GraphSession::run(CallShape shape, std::size_t steps)
    {
        if (shape == CallShape::Steps)
            return run_steps(steps);
        for (std::size_t i = 0; i < steps; ++i)
            if (run_steps(1) != SampleStatus::Completed)
                return SampleStatus::Failed;
        return SampleStatus::Completed;
    }

    void GraphSession::fail(const std::string& message)
    {
        if (failure_.empty())
            failure_ = message;
    }

    std::string GraphSession::ran_path() const
    {
        return layer_name(report_.layer);
    }

    RecordingFacts GraphSession::recording() const
    {
        const SushiRuntime::ReplayStatistics& replayed = report_.replay;
        RecordingFacts facts;
        facts.layout = SushiRuntime::name_of(replayed.layout);
        facts.lanes = replayed.lanes;
        facts.edges = replayed.edges;
        facts.idle_kernels = replayed.idle_kernels;
        facts.launch_steps = replayed.steps_per_launch;
        facts.predicted_step_us = replayed.predicted_step_us;
        facts.measured_step_us = replayed.measured_step_us;
        return facts;
    }

    const std::string& GraphSession::failure() const noexcept
    {
        return failure_;
    }

    SampleStatus GraphSession::run_steps(std::size_t steps)
    {
        if (!is_ready())
            return SampleStatus::Failed;
        SushiRuntime::Result<SushiRuntime::RunReport*, SushiRuntime::Error> ran =
            graph_->run(steps, report_);
        if (!ran)
        {
            fail(ran.error().message);
            return SampleStatus::Failed;
        }
        return SampleStatus::Completed;
    }
} // namespace GraphRuntimes
