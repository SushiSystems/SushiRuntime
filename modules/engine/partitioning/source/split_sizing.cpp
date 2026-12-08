/**************************************************************************/
/* split_sizing.cpp                                                       */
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
 * @file split_sizing.cpp
 * @brief Defines size_split().
 * @see modules/engine/partitioning/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/partitioning/split_sizing.hpp>

#include <algorithm>
#include <cmath>
#include <limits>
#include <numeric>
#include <optional>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        namespace
        {
            /** @brief Returns the speed of each device, zero for one that cannot run the node. */
            [[nodiscard]] std::vector<double> speeds_of(const std::vector<double>& device_times)
            {
                std::vector<double> speeds(device_times.size(), 0.0);
                bool any_timed = false;
                for (std::size_t device = 0; device < device_times.size(); ++device)
                {
                    const double time = device_times[device];
                    if (std::isfinite(time) && time > 0.0)
                    {
                        speeds[device] = 1.0 / time;
                        any_timed = true;
                    }
                }
                if (any_timed)
                    return speeds;
                for (std::size_t device = 0; device < device_times.size(); ++device)
                    speeds[device] = std::isfinite(device_times[device]) ? 1.0 : 0.0;
                return speeds;
            }

            /** @brief Holds the bisection steps of a common finish time; 2^-100 of the range. */
            constexpr int K_BISECTION_STEPS = 100;

            /** @brief Holds what every executor's part is priced over: the axis, its length, its grain and its cost. */
            struct SizingAxis
            {
                std::uint32_t axis = 0;    /**< The axis being cut. */
                std::uint64_t extent = 0;  /**< Length of the axis. */
                std::uint64_t grain = 1;   /**< The unit a cut falls on; at least 1. */
                const PartCost* cost = nullptr; /**< Operations and bytes of a range; not null. */
            };

            /** @brief Returns the seconds the operations of [begin, end) compute on executor. */
            [[nodiscard]] double compute_of(const SplitExecutor& executor, const SizingAxis& sizing,
                                            std::uint64_t begin, std::uint64_t end)
            {
                const SplitPart part{sizing.axis, begin, end, 0, 1};
                return executor.time.seconds(static_cast<double>(sizing.cost->operations_of(part)));
            }

            /** @brief Returns the seconds of launch and transfer [begin, end) pays on executor before it computes. */
            [[nodiscard]] double overhead_of(const SplitExecutor& executor, const SizingAxis& sizing,
                                             std::uint64_t begin, std::uint64_t end)
            {
                const SplitPart part{sizing.axis, begin, end, 0, 1};
                const double transfer =
                    executor.link != nullptr ? executor.link->transfer_seconds(sizing.cost->bytes_of(part)) : 0.0;
                return executor.launch_seconds + transfer;
            }

            /** @brief Returns when [begin, end) finishes on executor; zero for an empty range. */
            [[nodiscard]] double finish_of(const SplitExecutor& executor, const SizingAxis& sizing,
                                           std::uint64_t begin, std::uint64_t end)
            {
                if (end <= begin)
                    return 0.0;
                return overhead_of(executor, sizing, begin, end) + compute_of(executor, sizing, begin, end);
            }

            /** @brief Returns the cut of grain index step: step grains, or extent past it. */
            [[nodiscard]] std::uint64_t cut_at(const SizingAxis& sizing, std::uint64_t step)
            {
                return std::min(sizing.extent, step * sizing.grain);
            }

            /** @brief Returns the farthest cut from begin that executor finishes by time; begin when none is. */
            [[nodiscard]] std::uint64_t reach_of(const SplitExecutor& executor, const SizingAxis& sizing,
                                                 std::uint64_t begin, double time)
            {
                std::uint64_t low = begin / sizing.grain;
                std::uint64_t high = (sizing.extent + sizing.grain - 1) / sizing.grain;
                while (low < high)
                {
                    const std::uint64_t middle = low + (high - low + 1) / 2;
                    if (finish_of(executor, sizing, begin, cut_at(sizing, middle)) <= time)
                        low = middle;
                    else
                        high = middle - 1;
                }
                return std::max(begin, cut_at(sizing, low));
            }

            /** @brief Returns the length each executor in active takes when each runs as far as it can by time. */
            [[nodiscard]] std::vector<std::uint64_t> lengths_by(const std::vector<SplitExecutor>& executors,
                                                                const std::vector<bool>& active,
                                                                const SizingAxis& sizing, double time)
            {
                std::vector<std::uint64_t> lengths(executors.size(), 0);
                std::uint64_t begin = 0;
                for (std::size_t index = 0; index < executors.size() && begin < sizing.extent; ++index)
                {
                    if (!active[index])
                        continue;
                    const std::uint64_t end = reach_of(executors[index], sizing, begin, time);
                    lengths[index] = end - begin;
                    begin = end;
                }
                return lengths;
            }

            /** @brief Returns the summed lengths. */
            [[nodiscard]] std::uint64_t sum_of(const std::vector<std::uint64_t>& lengths)
            {
                return std::accumulate(lengths.begin(), lengths.end(), std::uint64_t{0});
            }

            /**
             * @brief Returns the length of each executor in active at the earliest finish time that covers the axis.
             *
             * A curve that falls with size may leave the bisection short of extent; the last executor with a
             * part, or the first active one, then takes the rest.
             */
            [[nodiscard]] std::vector<std::uint64_t> equal_finish_lengths(const std::vector<SplitExecutor>& executors,
                                                                          const std::vector<bool>& active,
                                                                          const SizingAxis& sizing)
            {
                double high = std::numeric_limits<double>::infinity();
                for (std::size_t index = 0; index < executors.size(); ++index)
                {
                    if (active[index])
                        high = std::min(high, finish_of(executors[index], sizing, 0, sizing.extent));
                }
                double low = 0.0;
                for (int step = 0; step < K_BISECTION_STEPS; ++step)
                {
                    const double middle = 0.5 * (low + high);
                    (sum_of(lengths_by(executors, active, sizing, middle)) >= sizing.extent ? high : low) = middle;
                }
                std::vector<std::uint64_t> lengths = lengths_by(executors, active, sizing, high);
                const std::uint64_t reached = sum_of(lengths);
                if (reached < sizing.extent)
                {
                    std::optional<std::size_t> taker;
                    for (std::size_t index = 0; index < executors.size(); ++index)
                    {
                        if (active[index] && (!taker || lengths[index] != 0))
                            taker = index;
                    }
                    lengths[*taker] += sizing.extent - reached;
                }
                return lengths;
            }

            /** @brief Returns the executor of active with the shortest part that computes in less than its overhead. */
            [[nodiscard]] std::optional<std::size_t> below_break_even(const std::vector<SplitExecutor>& executors,
                                                                      const std::vector<bool>& active,
                                                                      const std::vector<std::uint64_t>& lengths,
                                                                      const SizingAxis& sizing)
            {
                std::optional<std::size_t> shortest;
                std::uint64_t begin = 0;
                for (std::size_t index = 0; index < executors.size(); ++index)
                {
                    const std::uint64_t end = begin + lengths[index];
                    if (active[index] && end > begin &&
                        compute_of(executors[index], sizing, begin, end) <
                            overhead_of(executors[index], sizing, begin, end) &&
                        (!shortest || lengths[index] < lengths[*shortest]))
                        shortest = index;
                    begin = end;
                }
                return shortest;
            }
        } // namespace

        std::vector<SizedPart> size_split(std::uint32_t axis, std::uint64_t extent,
                                          const std::vector<double>& device_times)
        {
            const std::vector<double> speeds = speeds_of(device_times);
            double total = 0.0;
            std::optional<std::size_t> fastest;
            for (std::size_t device = 0; device < speeds.size(); ++device)
            {
                total += speeds[device];
                if (speeds[device] > 0.0 && (!fastest || speeds[device] > speeds[*fastest]))
                    fastest = device;
            }
            if (extent == 0 || !fastest)
                return {};

            std::vector<std::uint64_t> shares(speeds.size(), 0);
            std::uint64_t given = 0;
            for (std::size_t device = 0; device < speeds.size(); ++device)
            {
                const double exact = std::floor(static_cast<double>(extent) * speeds[device] / total);
                const std::uint64_t left = extent - given;
                const std::uint64_t share =
                    exact >= static_cast<double>(left) ? left : static_cast<std::uint64_t>(exact);
                shares[device] = share;
                given += share;
            }
            shares[*fastest] += extent - given;

            std::size_t count = 0;
            for (const std::uint64_t share : shares)
                count += share != 0 ? 1 : 0;

            std::vector<SizedPart> parts;
            parts.reserve(count);
            std::uint64_t begin = 0;
            for (std::size_t device = 0; device < shares.size(); ++device)
            {
                if (shares[device] == 0)
                    continue;
                const SplitPart part{axis, begin, begin + shares[device], parts.size(), count};
                parts.push_back(SizedPart{device, part});
                begin += shares[device];
            }
            return parts;
        }

        std::vector<SizedPart> size_split(std::uint32_t axis, std::uint64_t extent, std::size_t grain,
                                          const PartCost& cost, const std::vector<SplitExecutor>& executors)
        {
            const SizingAxis sizing{axis, extent, std::max<std::uint64_t>(grain, 1), &cost};
            std::vector<bool> active(executors.size(), false);
            std::size_t runnable = 0;
            for (std::size_t index = 0; index < executors.size(); ++index)
            {
                active[index] = !executors[index].time.is_empty() &&
                                std::isfinite(finish_of(executors[index], sizing, 0, extent));
                runnable += active[index] ? 1 : 0;
            }
            if (extent == 0 || runnable == 0)
                return {};

            std::vector<std::uint64_t> lengths = equal_finish_lengths(executors, active, sizing);
            while (runnable > 1)
            {
                const std::optional<std::size_t> dropped = below_break_even(executors, active, lengths, sizing);
                if (!dropped)
                    break;
                active[*dropped] = false;
                --runnable;
                lengths = equal_finish_lengths(executors, active, sizing);
            }

            const auto count = static_cast<std::size_t>(
                std::count_if(lengths.begin(), lengths.end(), [](std::uint64_t length) { return length != 0; }));
            std::vector<SizedPart> parts;
            parts.reserve(count);
            std::uint64_t begin = 0;
            for (std::size_t index = 0; index < lengths.size(); ++index)
            {
                if (lengths[index] == 0)
                    continue;
                const SplitPart part{axis, begin, begin + lengths[index], parts.size(), count};
                parts.push_back(SizedPart{index, part});
                begin += lengths[index];
            }
            return parts;
        }
    } // namespace Internal::Coherence
} // namespace SushiRuntime
