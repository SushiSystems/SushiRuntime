/**************************************************************************/
/* benchmark_link_security.cpp                                            */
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
 * @file benchmark_link_security.cpp
 * @brief Measures what proving a connection and sealing its frames cost one thread.
 * @see tests/extension/link_security/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/link_security/frame_decoder.hpp>
#include <SushiRuntime/link_security/frame_encoder.hpp>
#include <SushiRuntime/link_security/link_handshake.hpp>
#include <SushiRuntime/link_security/master_handshake.hpp>
#include <SushiRuntime/link_security/worker_handshake.hpp>
#include <SushiRuntime/measurement/measurement.hpp>
#include <SushiRuntime/transport/message_type.hpp>
#include <SushiRuntime/transport/transport.hpp>

#include "handshake_example.hpp"
#include "support/octet_text.hpp"
#include "whole_handshake.hpp"

using namespace SushiRuntime::Distributed;
using SushiRuntime::Test::MeasurementLabel;
using TestSupport::bytes_of;
using TestSupport::counting;
using TestSupport::example_secret;
using TestSupport::HandshakeOutcome;
using TestSupport::shake_hands;

namespace
{
    /** @brief Counts the samples taken before the timed ones. */
    constexpr std::size_t K_WARM_UP_SAMPLES = 3;

    /** @brief Counts the timed samples of a case. */
    constexpr std::size_t K_TIMED_SAMPLES = 15;

    /** @brief Counts the payload bytes one sample seals and opens. */
    constexpr std::size_t K_SAMPLE_BYTES = std::size_t{32} * 1024 * 1024;

    /** @brief Counts the handshakes of one sample. */
    constexpr std::size_t K_SAMPLE_HANDSHAKES = 16;

    /** @brief Holds the seconds each end of a connection has worked. */
    struct EndSeconds
    {
        double worker = 0.0; /**< The worker's end, which seals. */
        double master = 0.0; /**< The master's end, which opens. */
    };

    /** @brief Holds one figure of each end per sample. */
    struct EndSamples
    {
        std::vector<double> worker; /**< The figures of the worker's end. */
        std::vector<double> master; /**< The figures of the master's end. */
    };

    /** @brief Runs @p work, adds the time it took to @p seconds and returns its result. */
    template <typename Work>
    auto add_time(double& seconds, Work&& work)
    {
        const auto begin = std::chrono::steady_clock::now();
        auto result = std::forward<Work>(work)();
        const auto end = std::chrono::steady_clock::now();
        seconds += std::chrono::duration<double>(end - begin).count();
        return result;
    }

    /** @brief Runs another side's part of a handshake and times each of its steps. */
    class TimedHandshake final : public LinkHandshake
    {
        public:
            /** @brief Adds the time of @p side to @p seconds; both outlive this object. */
            TimedHandshake(LinkHandshake& side, double& seconds) : side_(side), seconds_(seconds)
            {

            }

            /** @brief Opens the side. */
            [[nodiscard]] HandshakeStep open() override
            {
                return add_time(seconds_, [this] { return side_.open(); });
            }

            /** @brief Returns what the side wants. */
            [[nodiscard]] std::size_t wanted() const noexcept override
            {
                return side_.wanted();
            }

            /** @brief Hands the bytes to the side. */
            [[nodiscard]] HandshakeStep take(SushiRuntime::span<const std::byte> bytes) override
            {
                return add_time(seconds_, [this, bytes] { return side_.take(bytes); });
            }

        private:
            /// @brief The side that is timed.
            LinkHandshake& side_;

            /// @brief Where its time goes.
            double& seconds_;
    };

    /** @brief Runs a handshake whose sides draw their keys and adds the time of each. */
    HandshakeOutcome connect(EndSeconds& spent)
    {
        const std::vector<std::uint8_t> secret = example_secret();
        WorkerHandshake worker(bytes_of(secret));
        MasterHandshake master(bytes_of(secret));
        TimedHandshake timed_worker(worker, spent.worker);
        TimedHandshake timed_master(master, spent.master);
        return shake_hands(timed_worker, timed_master);
    }

    /**
     * @brief Runs the samples of one case and keeps those after its warm-up.
     * @param run_sample Runs the work of one sample and adds its time to the EndSeconds it gets.
     * @param figure_of Turns the seconds of one end into the figure to report.
     */
    template <typename Sample, typename Figure>
    EndSamples take_samples(Sample&& run_sample, Figure&& figure_of)
    {
        EndSamples samples;
        for (std::size_t sample = 0; sample < K_WARM_UP_SAMPLES + K_TIMED_SAMPLES; ++sample)
        {
            EndSeconds spent;
            run_sample(spent);
            if (sample < K_WARM_UP_SAMPLES)
                continue;
            samples.worker.push_back(figure_of(spent.worker));
            samples.master.push_back(figure_of(spent.master));
        }
        return samples;
    }

    /** @brief Prints the figures of one end of a case. */
    void report(const char* case_name, const char* unit, std::size_t size,
                std::vector<double> samples)
    {
        MeasurementLabel label;
        label.benchmark = "link_security";
        label.case_name = case_name;
        label.unit = unit;
        label.worker_count = 1;
        label.problem_size = size;
        SushiRuntime::Test::print_measurement(label,
                                              SushiRuntime::Test::summarize(std::move(samples)));
    }
} // namespace

/** @brief Measures the bytes a second one end seals and the other opens, by frame size. */
TEST(Benchmark_LinkSecurity, FrameThroughput)
{
    for (const std::size_t frame_bytes : {std::size_t{256} * 1024, std::size_t{1024} * 1024})
    {
        EndSeconds handshake;
        const HandshakeOutcome connection = connect(handshake);
        ASSERT_TRUE(connection.worker.keys.has_value());
        ASSERT_TRUE(connection.master.keys.has_value());
        FrameEncoder encoder(connection.worker.keys);
        FrameDecoder decoder(connection.master.keys);

        const std::vector<std::byte> plain = counting<std::byte>(0, frame_bytes);
        OutboundFrame frame;
        frame.type = MessageType::BufferChunk;
        frame.payload = plain;
        std::vector<std::byte> header;
        bool is_intact = true;

        const auto seal = [&]
        {
            encoder.encode(frame, header);
            return frame.payload.size() > frame_bytes;
        };
        const auto open = [&]
        {
            return !decoder.take_header({header.data(), header.size()}).has_value() &&
                   !decoder.take_body({frame.payload.data(), frame.payload.size()}).has_value();
        };
        const auto run_sample = [&](EndSeconds& spent)
        {
            for (std::size_t sent = 0; sent < K_SAMPLE_BYTES; sent += frame_bytes)
            {
                is_intact = add_time(spent.worker, seal) && add_time(spent.master, open) &&
                            is_intact;
                frame.payload.resize(frame_bytes);
            }
        };
        const auto mebibytes_per_second = [](double seconds)
        {
            return static_cast<double>(K_SAMPLE_BYTES) / (1024.0 * 1024.0) / seconds;
        };
        EndSamples samples = take_samples(run_sample, mebibytes_per_second);

        ASSERT_TRUE(is_intact && frame.payload == plain) << "a frame did not open";
        report("seal", "MiB_per_s", frame_bytes, std::move(samples.worker));
        report("open", "MiB_per_s", frame_bytes, std::move(samples.master));
    }
}

/** @brief Measures the time each side of a handshake takes, its key pair included. */
TEST(Benchmark_LinkSecurity, Handshake)
{
    std::size_t proven = 0;
    const auto run_sample = [&proven](EndSeconds& spent)
    {
        for (std::size_t handshake = 0; handshake < K_SAMPLE_HANDSHAKES; ++handshake)
            proven += connect(spent).master.state == HandshakeState::Proven ? 1 : 0;
    };
    const auto microseconds_each = [](double seconds)
    {
        return seconds * 1e6 / static_cast<double>(K_SAMPLE_HANDSHAKES);
    };
    EndSamples samples = take_samples(run_sample, microseconds_each);

    ASSERT_EQ(proven, (K_WARM_UP_SAMPLES + K_TIMED_SAMPLES) * K_SAMPLE_HANDSHAKES);
    report("handshake_worker", "us", K_SAMPLE_HANDSHAKES, std::move(samples.worker));
    report("handshake_master", "us", K_SAMPLE_HANDSHAKES, std::move(samples.master));
}
