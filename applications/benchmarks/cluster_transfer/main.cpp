/**************************************************************************/
/* main.cpp                                                               */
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
 * @file main.cpp
 * @brief Runs the master of the cluster_transfer benchmark against one worker.
 * @author Mustafa Garip
 * @see applications/benchmarks/cluster_transfer/README.md
 */

#include <algorithm>
#include <cstddef>
#include <cstdio>
#include <exception>
#include <memory>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/cluster_load/cluster_statistics.hpp>
#include <SushiRuntime/cluster_load/offload_policy.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/core/version.hpp>
#include <SushiRuntime/distributed/cluster.hpp>
#include <SushiRuntime/distributed/shared_secret.hpp>
#include <SushiRuntime/distributed/tcp_transport.hpp>
#include <SushiRuntime/machine/node_facts.hpp>

#include "result_sheet.hpp"
#include "run_options.hpp"
#include "transfer_case.hpp"

namespace
{
    using namespace ClusterTransfer;
    using SushiRuntime::Distributed::Cluster;
    using SushiRuntime::Distributed::ClusterOptions;
    using SushiRuntime::Distributed::LeastLoadedOffloadPolicy;
    using SushiRuntime::Distributed::SharedSecret;
    using SushiRuntime::Distributed::TCPMasterOptions;
    using SushiRuntime::Distributed::TCPTransport;
    using SushiRuntime::Distributed::WorkerSnapshot;

    /** @brief Holds the floats of one MiB. */
    constexpr std::size_t K_FLOATS_PER_MEBIBYTE = 1024 * 1024 / sizeof(float);

    /** @brief Returns the system a machine runs, as a report names it. */
    const char* system_name(SushiRuntime::OperatingSystem system) noexcept
    {
        switch (system)
        {
            case SushiRuntime::OperatingSystem::Linux: return "Linux";
            case SushiRuntime::OperatingSystem::Windows: return "Windows";
            case SushiRuntime::OperatingSystem::Unknown: break;
        }
        return "unknown system";
    }

    /** @brief Returns a machine's name, its system and its devices as one line. */
    std::string describe(const SushiRuntime::NodeFacts& facts)
    {
        std::string text = facts.name + ", " + system_name(facts.operating_system);
        for (const SushiRuntime::DeviceFacts& device : facts.devices)
            text += ", " + device.name;
        return text;
    }

    /** @brief Writes what the figures depend on: the build, both machines and the link. */
    void write_facts(ResultSheet& sheet, const SushiRuntime::NodeFacts& master,
                     const WorkerSnapshot& worker, const RunOptions& options)
    {
#ifdef NDEBUG
        const char* const build = "release";
#else
        const char* const build = "debug";
#endif
        sheet.note(std::string("SushiRuntime ") + SushiRuntime::runtime_version_string() + ", " +
                   build + " build");
        sheet.note("master: " + describe(master));
        sheet.note("worker: " + describe(worker.facts) + ", at " + worker.endpoint);
        sheet.note(std::string("frames: ") +
                   (options.secret_file.empty() ? "plain" : "sealed") + "; buffers: " +
                   SushiRuntime::residency_name(options.memory) + "; samples: " +
                   std::to_string(options.samples) + " after " +
                   std::to_string(options.warm_ups) + " untimed");
    }

    /**
     * @brief Measures one kind of traffic and writes its median and its quartiles.
     * @return The median in milliseconds, or nothing when the case has no result.
     */
    std::optional<double> measure_time(ResultSheet& sheet, TransferCase& transfer, Traffic traffic,
                                       const std::string& name, const RunOptions& options)
    {
        CaseResult result = transfer.run(traffic, options.warm_ups, options.samples);
        if (!result.failure.empty())
        {
            sheet.note(name + " has no figure: " + result.failure);
            return std::nullopt;
        }
        std::vector<double>& sorted = result.milliseconds;
        std::sort(sorted.begin(), sorted.end());
        const double median = sorted[sorted.size() / 2];
        sheet.figure(name + ".median", median, "ms");
        sheet.figure(name + ".lower_quartile", sorted[sorted.size() / 4], "ms");
        sheet.figure(name + ".upper_quartile", sorted[sorted.size() * 3 / 4], "ms");
        return median;
    }

    /**
     * @brief Measures one kind of traffic and writes its rate behind its times.
     * @return Whether the case has a result.
     */
    bool measure_rate(ResultSheet& sheet, TransferCase& transfer, Traffic traffic,
                      const std::string& name, const RunOptions& options)
    {
        const std::optional<double> median = measure_time(sheet, transfer, traffic, name, options);
        if (!median)
            return false;
        const double mebibytes =
            static_cast<double>(transfer.bytes_moved(traffic)) / (1024.0 * 1024.0);
        sheet.figure(name + ".rate", mebibytes / (*median / 1000.0), "MiB/s");
        return true;
    }

    /** @brief Measures the smallest task, then both kinds of traffic at every size. */
    bool measure_all(ResultSheet& sheet, SushiRuntime::Runtime& runtime, Cluster& cluster,
                     const RunOptions& options)
    {
        TransferCase smallest(runtime, cluster, 1, options.memory);
        bool is_whole =
            measure_time(sheet, smallest, Traffic::OutputOnly, "latency", options).has_value();
        for (const std::size_t size : options.mebibytes)
        {
            TransferCase transfer(runtime, cluster, size * K_FLOATS_PER_MEBIBYTE, options.memory);
            const std::string name = std::to_string(size) + "MiB";
            is_whole &=
                measure_rate(sheet, transfer, Traffic::BothWays, name + ".both_ways", options);
            is_whole &=
                measure_rate(sheet, transfer, Traffic::OutputOnly, name + ".output", options);
        }
        return is_whole;
    }

    /** @brief Prints why the benchmark stopped and returns its exit code. */
    int fail(const std::string& reason)
    {
        std::fprintf(stderr, "sr_cluster_transfer: %s\n", reason.c_str());
        return 1;
    }

    /**
     * @brief Attaches a master, waits for the worker and measures.
     * @return 0 when every case has a result, and 1 otherwise.
     */
    int run_benchmark(const RunOptions& options)
    {
        TCPMasterOptions listener;
        listener.bind = options.listen;
        if (!options.secret_file.empty())
        {
            SushiRuntime::Result<SharedSecret> secret =
                SharedSecret::from_file(options.secret_file);
            if (!secret)
                return fail(secret.error().message);
            listener.secret = std::move(*secret);
        }

        auto runtime = SushiRuntime::Runtime::create().value();
        ClusterOptions cluster_options;
        // Every task leaves, whatever its size; the default policy keeps small ones here.
        cluster_options.policy = std::make_shared<LeastLoadedOffloadPolicy>(0);
        SushiRuntime::Result<Cluster> cluster = Cluster::attach(
            runtime, TCPTransport::make_master(std::move(listener)), std::move(cluster_options));
        if (!cluster)
            return fail(cluster.error().message);

        std::fprintf(stderr, "sr_cluster_transfer: waiting for a worker on %s\n",
                     options.listen.to_string().c_str());
        if (!cluster->wait_for_workers(1, options.worker_wait))
            return fail("no worker registered in time");

        ResultSheet sheet(options.results);
        write_facts(sheet, runtime.topology(), cluster->statistics().workers.front(), options);
        const bool is_whole = measure_all(sheet, runtime, *cluster, options);
        if (!sheet.is_complete())
            return fail("cannot write '" + options.results.string() + "'");
        return is_whole ? 0 : 1;
    }
} // namespace

/** @brief Reads the command line and runs the benchmark. */
int main(int argc, char** argv)
{
    const ParsedOptions parsed = parse_run_options({argv + 1, argv + argc});
    if (!parsed.error.empty())
    {
        std::fprintf(stderr, "sr_cluster_transfer: %s\n%s", parsed.error.c_str(),
                     usage_text().c_str());
        return 2;
    }
    try
    {
        return run_benchmark(parsed.options);
    }
    catch (const std::exception& error)
    {
        return fail(error.what());
    }
}
