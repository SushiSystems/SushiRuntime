/**************************************************************************/
/* replay_statistics.hpp                                                  */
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
 * @file replay_statistics.hpp
 * @brief Declares ReplayStatistics, what a replayed run submitted, and how a recording is laid out.
 * @author Mustafa Garip
 * @see modules/foundation/report/README.md
 */

#pragma once

#include <cstddef>
#include <cstdint>

namespace SushiRuntime
{
    /** @brief Names how a recorded command graph lays the nodes of a plan out. */
    enum class RecordedLayout : std::uint8_t
    {
        None,        /**< No recording was replayed. */
        OneLane,     /**< Each node after the one before it, in the plan's order. */
        CostedLanes, /**< The lanes the cost model predicted fastest. */
        FixedLanes,  /**< The lanes RuntimeConfig::replay_lane_count asked for. */
        EveryEdge,   /**< Every dependency of the plan as an edge. */
        /**
         * @brief One lane recorded through an in-order queue, when the device refused the others.
         */
        InOrderQueue
    };

    /** @brief Returns the name of @p layout as a string literal, such as "costed". */
    [[nodiscard]] constexpr const char* name_of(RecordedLayout layout) noexcept
    {
        switch (layout)
        {
            case RecordedLayout::OneLane: return "one-lane";
            case RecordedLayout::CostedLanes: return "costed";
            case RecordedLayout::FixedLanes: return "fixed-lanes";
            case RecordedLayout::EveryEdge: return "every-edge";
            case RecordedLayout::InOrderQueue: return "in-order-queue";
            case RecordedLayout::None: break;
        }
        return "none";
    }

    /**
     * @brief Describes the recording a replayed run submitted; every field keeps its default when
     *        the run replayed no step.
     */
    struct ReplayStatistics
    {
            /** @brief How the recording lays the plan's nodes out. */
            RecordedLayout layout = RecordedLayout::None;
            /** @brief Lanes of the layout; the node count when every dependency is an edge. */
            std::uint32_t lanes = 0;
            std::size_t edges = 0; /**< Edges between the plan's nodes in one recorded step. */
            /** @brief Idle kernels recorded at the ends of the graph, two at most. */
            std::size_t idle_kernels = 0;
            std::size_t steps_per_launch = 0; /**< Steps of the plan one submission runs. */
            /** @brief Step time the cost model predicts for one step a launch, or zero for none. */
            double predicted_step_us = 0.0;
            /** @brief Median step time the lane race measured, or zero for no race. */
            double measured_step_us = 0.0;
    };
} // namespace SushiRuntime
