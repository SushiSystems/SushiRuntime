/**************************************************************************/
/* test_cross_vendor_copy.cpp                                             */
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
 * @file test_cross_vendor_copy.cpp
 * @brief Tests a buffer written on a CUDA device and read on a HIP device through the host-staged path.
 * @see tests/surface/api/graph/plumbing/README.md
 * @author Mustafa Garip
 */

#include <chrono>
#include <cstddef>
#include <cstdint>
#include <iostream>
#include <memory>
#include <mutex>
#include <optional>
#include <string>
#include <tuple>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/graph/access.hpp>
#include <SushiRuntime/api/graph/recorder.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/api/vocabulary/dependencies.hpp>
#include <SushiRuntime/machine/device_description.hpp>
#include <SushiRuntime/machine/device_kind.hpp>
#include <SushiRuntime/task/handle_location.hpp>
#include <SushiRuntime/report/transfer_observer.hpp>

#include "support/runtime_environment.hpp"

using namespace SushiRuntime;

/** @brief Tests the copy between two devices of two vendors. */
namespace CrossVendorCopyTests
{
    namespace
    {
        /** @brief The size of the buffer the copy moves. */
        constexpr std::size_t K_BYTES = std::size_t{64} * 1024 * 1024;

        /** @brief The number of elements in the buffer. */
        constexpr std::size_t K_COUNT = K_BYTES / sizeof(std::uint32_t);

        /** @brief The multiplier the writing node uses; odd, so the elements of the buffer take different values. */
        constexpr std::uint32_t K_SPREAD = 2654435761u;

        /** @brief Returns whether a backend is the CUDA backend. */
        bool is_cuda(sycl::backend backend) noexcept
        {
#if defined(SYCL_IMPLEMENTATION_ACPP)
            return backend == sycl::backend::cuda;
#else
            return backend == sycl::backend::ext_oneapi_cuda;
#endif
        }

        /** @brief Returns whether a backend is the HIP backend. */
        bool is_hip(sycl::backend backend) noexcept
        {
#if defined(SYCL_IMPLEMENTATION_ACPP)
            return backend == sycl::backend::hip;
#else
            return backend == sycl::backend::ext_oneapi_hip;
#endif
        }

        /** @brief Returns the index of the first GPU of the runtime whose backend @p wanted accepts. */
        template <class Wanted>
        std::optional<std::size_t> first_gpu(const Runtime& runtime, Wanted wanted)
        {
            for (const DeviceDescription& device : runtime.advanced().devices())
                if (device.kind == DeviceKind::GPU && wanted(device.backend))
                    return device.index;
            return std::nullopt;
        }

        /** @brief Keeps every copy the runtime's paths report; safe from several workers. */
        class RecordingObserver final : public SushiRuntime::TransferObserver
        {
            public:
                /** @brief Holds one copy: the path name and the two spaces. */
                struct Copy
                {
                    std::string path;          /**< Name of the path that took it. */
                    MemorySpaceID source;      /**< Space read from. */
                    MemorySpaceID destination; /**< Space written to. */
                };

                void copied(const SushiRuntime::TransferRecord& record) override
                {
                    const std::lock_guard<std::mutex> hold(lock_);
                    copies_.push_back(Copy{std::string(record.path), record.source, record.destination});
                }

                /** @brief Returns the copies heard so far, in the order they were heard. */
                [[nodiscard]] std::vector<Copy> copies() const
                {
                    const std::lock_guard<std::mutex> hold(lock_);
                    return copies_;
                }

            private:
                mutable std::mutex lock_;  /**< Guards copies_. */
                std::vector<Copy> copies_; /**< The copies heard. */
        };

        /** @brief Returns the seconds a callable takes. */
        template <class Callable>
        double seconds_of(Callable&& callable)
        {
            const auto begin = std::chrono::steady_clock::now();
            callable();
            return std::chrono::duration<double>(std::chrono::steady_clock::now() - begin).count();
        }

        /** @brief Returns the host reference of the buffer the reading node writes. */
        std::vector<std::uint32_t> reference_result()
        {
            std::vector<std::uint32_t> expected(K_COUNT);
            for (std::size_t index = 0; index < K_COUNT; ++index)
                expected[index] = static_cast<std::uint32_t>(index) * K_SPREAD + 1u;
            return expected;
        }

        /** @brief Moves K_BYTES from one device to another through a pageable host vector, and returns the seconds it took. */
        double pageable_copy_seconds(const Runtime& runtime, std::size_t source, std::size_t destination,
                                     const std::uint32_t* from, std::uint32_t* to)
        {
            std::vector<std::uint32_t> staging(K_COUNT);
            return seconds_of([&]
            {
                runtime.advanced().queue(DeviceIndex{source}).memcpy(staging.data(), from, K_BYTES).wait();
                runtime.advanced().queue(DeviceIndex{destination}).memcpy(to, staging.data(), K_BYTES).wait();
            });
        }

        /** @brief Prints one bandwidth line: the name, the rate and the time. */
        void print_bandwidth(const std::string& name, double seconds)
        {
            const double mebibytes = static_cast<double>(K_BYTES) / (1024.0 * 1024.0);
            std::cout << name << ' ' << mebibytes / seconds << " MiB/s (" << seconds << " s for "
                      << mebibytes << " MiB)\n";
        }
    } // namespace

    /** @brief Fixture of the cross-vendor tests; they skip on a machine without a CUDA and a HIP GPU. */
    class Large_CrossVendorCopy : public TestSupport::RuntimeTest
    {
        protected:
            /** @brief Finds the two GPUs, or skips the test naming the one the machine lacks. */
            void SetUp() override
            {
                const std::optional<std::size_t> cuda = first_gpu(runtime(), is_cuda);
                const std::optional<std::size_t> hip = first_gpu(runtime(), is_hip);
                if (!cuda)
                    GTEST_SKIP() << "the runtime drives no CUDA GPU; the copy needs one to write the buffer.";
                if (!hip)
                    GTEST_SKIP() << "the runtime drives no HIP GPU; the copy needs one to read the buffer.";
                cuda_ = *cuda;
                hip_ = *hip;
            }

            std::size_t cuda_ = 0; /**< Index of the CUDA GPU. */
            std::size_t hip_ = 0;  /**< Index of the HIP GPU. */
    };

    /**
     * @brief Tests that a 64 MiB buffer written by a node on the CUDA GPU reads equal on the HIP GPU.
     *
     * Each node sits where the buffer it writes lives. An observer installed through
     * AdvancedControls hears every copy, and each copy between the two devices took the host-staged
     * path. The test prints the bandwidth of the whole run and of a copy through pageable host
     * memory; it asserts neither.
     */
    TEST_F(Large_CrossVendorCopy, ABufferWrittenOnTheCUDADeviceReadsEqualOnTheHIPDevice)
    {
        const Runtime& rt = runtime();
        const auto observer = std::make_shared<RecordingObserver>();
        rt.advanced().install_transfer_observer(observer);
        // The integrated HIP GPU offers no shared USM, so each buffer is device memory of its own GPU.
        auto written = rt.buffer<std::uint32_t>(K_COUNT, DeviceIndex{cuda_}, Residency::Device).value();
        auto result = rt.buffer<std::uint32_t>(K_COUNT, DeviceIndex{hip_}, Residency::Device).value();
        auto world = rt.dynamic_graph();
        Recorder& recorder = world.region(0).recorder();
        recorder.captured_kernel(K_COUNT, Access(Reads(), Writes(written)), std::make_tuple(written.data()),
                                 std::vector<GlobalHandle>{written.handle()},
                                 [](std::size_t index, std::uint32_t* target)
                                 { target[index] = static_cast<std::uint32_t>(index) * K_SPREAD; });
        recorder.captured_kernel(K_COUNT, Access(Reads(written), Writes(result)),
                                 std::make_tuple(static_cast<const std::uint32_t*>(written.data()), result.data()),
                                 std::vector<GlobalHandle>{written.handle(), result.handle()},
                                 [](std::size_t index, const std::uint32_t* source, std::uint32_t* target)
                                 { target[index] = source[index] + 1u; });

        const double run_seconds = seconds_of([&] { EXPECT_TRUE(world.run()); });

        rt.advanced().install_transfer_observer(nullptr);

        EXPECT_EQ(result.read_range({0, K_COUNT}).value(), reference_result());
        const MemorySpaceID cuda_space = Internal::Graph::device_memory_space(cuda_);
        const MemorySpaceID hip_space = Internal::Graph::device_memory_space(hip_);
        std::size_t cuda_to_hip = 0;
        for (const RecordingObserver::Copy& copy : observer->copies())
        {
            const bool between = (copy.source == cuda_space && copy.destination == hip_space) ||
                                 (copy.source == hip_space && copy.destination == cuda_space);
            if (!between)
                continue;
            EXPECT_EQ(copy.path, "host_staged");
            if (copy.source == cuda_space)
                ++cuda_to_hip;
        }
        EXPECT_GE(cuda_to_hip, 1U);
        print_bandwidth("cross_vendor.write_copy_read.pinned_ring", run_seconds);
        print_bandwidth("cross_vendor.copy_only.pageable",
                        pageable_copy_seconds(rt, cuda_, hip_, written.data(), result.data()));
    }
} // namespace CrossVendorCopyTests
