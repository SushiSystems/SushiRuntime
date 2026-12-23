/**************************************************************************/
/* test_usm_host_access.cpp                                               */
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
 * @file test_usm_host_access.cpp
 * @brief Tests USMHostAccess: which kinds of memory a device copies and what a failed copy gives.
 * @see tests/platform/memory/README.md
 * @author Mustafa Garip
 */

#include <SushiRuntime/memory/usm_host_access.hpp>

#include <cstddef>
#include <memory>
#include <optional>
#include <stdexcept>
#include <string>
#include <utility>
#include <vector>

#include <gtest/gtest.h>

#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/memory/guarded_device_pages.hpp>
#include <SushiRuntime/memory/guarded_usm_source.hpp>
#include <SushiRuntime/memory/host_usm_source.hpp>
#include <SushiRuntime/memory/usm_allocator.hpp>
#include <SushiRuntime/memory/usm_request.hpp>
#include <SushiRuntime/memory/usm_source.hpp>

using SushiRuntime::Result;
using SushiRuntime::Internal::Memory::GuardedDevicePages;
using SushiRuntime::Internal::Memory::make_guarded_usm_source;
using SushiRuntime::Internal::Memory::make_host_usm_source;
using SushiRuntime::Internal::Memory::USMAllocator;
using SushiRuntime::Internal::Memory::USMHostAccess;
using SushiRuntime::Internal::Memory::USMKind;
using SushiRuntime::Internal::Memory::USMRequest;
using SushiRuntime::Internal::Memory::USMSource;

namespace
{
    /** @brief Holds the length of every allocation, in bytes. */
    constexpr std::size_t K_BYTES = 64;

    /**
     * @brief Holds the device every allocation is made on, so device 0 is never right by accident.
     */
    constexpr std::size_t K_DEVICE = 1;

    /**
     * @brief Records the device of each copy a host source of two devices makes, and can fail them.
     */
    class RecordingUSMSource final : public USMSource
    {
        public:
            /** @brief Builds a source whose copies are noted in @p copies. */
            explicit RecordingUSMSource(std::vector<std::size_t>& copies) : copies_(copies)
            {

            }

            /** @brief Makes every later copy throw a std::runtime_error with @p message. */
            void refuse_copies(std::string message)
            {
                refusal_ = std::move(message);
            }

            [[nodiscard]] std::size_t device_count() const noexcept override
            {
                return inner_->device_count();
            }

            [[nodiscard]] void* allocate(const USMRequest& request) override
            {
                return inner_->allocate(request);
            }

            void free(void* address, std::size_t device_index) override
            {
                inner_->free(address, device_index);
            }

            [[nodiscard]] bool shares_context(std::size_t first, std::size_t second) const override
            {
                return inner_->shares_context(first, second);
            }

            void copy(void* destination, const void* source, std::size_t bytes,
                      std::size_t device_index) override
            {
                copies_.push_back(device_index);
                if (refusal_.has_value())
                    throw std::runtime_error(*refusal_);
                inner_->copy(destination, source, bytes, device_index);
            }

            [[nodiscard]] std::string device_name(std::size_t index) const override
            {
                return inner_->device_name(index);
            }

            [[nodiscard]] std::optional<USMKind> kind_of(const void* address,
                                                         std::size_t device_index) const override
            {
                return inner_->kind_of(address, device_index);
            }

        private:
            /// @brief Serves the memory.
            std::unique_ptr<USMSource> inner_ = make_host_usm_source(K_DEVICE + 1);

            /// @brief The device of each copy, in order; the fixture reads it.
            std::vector<std::size_t>& copies_;

            /// @brief What copy() throws; nothing while copies succeed.
            std::optional<std::string> refusal_;
    };

    /** @brief Returns K_BYTES bytes that differ by position. */
    std::vector<std::byte> pattern()
    {
        std::vector<std::byte> bytes(K_BYTES);
        for (std::size_t index = 0; index < bytes.size(); ++index)
            bytes[index] = static_cast<std::byte>(index + 1);
        return bytes;
    }

    /** @brief Builds a USMHostAccess over a source that records its copies. */
    class Small_USMHostAccess : public ::testing::Test
    {
        protected:
            /** @brief Hands a recording source to the allocator and keeps a view of it. */
            Small_USMHostAccess()
            {
                auto source = std::make_unique<RecordingUSMSource>(copies_);
                source_ = source.get();
                allocator_ = std::make_shared<USMAllocator>(std::move(source));
                access_ = std::make_unique<USMHostAccess>(allocator_);
            }

            /** @brief Returns K_BYTES of USM of a kind on K_DEVICE; the case frees it. */
            [[nodiscard]] void* allocate(USMKind kind)
            {
                return allocator_->allocate(USMRequest{kind, K_BYTES, 0, K_DEVICE});
            }

            /// @brief The device of each copy the source made.
            std::vector<std::size_t> copies_;

            /// @brief The source, owned by allocator_.
            RecordingUSMSource* source_ = nullptr;

            /// @brief The allocator the port is built on.
            std::shared_ptr<USMAllocator> allocator_;

            /// @brief The port under test.
            std::unique_ptr<USMHostAccess> access_;
    };

    /** @brief Runs a case once per kind a host thread must not dereference. */
    class Small_USMHostAccessDeviceCopy : public Small_USMHostAccess,
                                          public ::testing::WithParamInterface<USMKind>
    {
    };
} // namespace

/**
 * @brief Tests that bytes reach Shared and Device memory, and come back, through its own device.
 */
TEST_P(Small_USMHostAccessDeviceCopy, TheAllocationsDeviceMakesTheCopy)
{
    void* const allocation = allocate(GetParam());
    ASSERT_NE(allocation, nullptr);
    const std::vector<std::byte> written = pattern();
    std::vector<std::byte> back(K_BYTES);

    ASSERT_TRUE(static_cast<bool>(access_->write(K_DEVICE, allocation, written.data(), K_BYTES)));
    ASSERT_TRUE(static_cast<bool>(access_->read(K_DEVICE, back.data(), allocation, K_BYTES)));

    EXPECT_EQ(back, written);
    EXPECT_EQ(copies_, (std::vector<std::size_t>{K_DEVICE, K_DEVICE}));
    allocator_->release(allocation, K_DEVICE);
}

INSTANTIATE_TEST_SUITE_P(Kinds, Small_USMHostAccessDeviceCopy,
                         ::testing::Values(USMKind::Shared, USMKind::Device));

/** @brief Tests that an address inside a Device allocation is copied by the device too. */
TEST_F(Small_USMHostAccess, AnAddressInsideADeviceAllocationIsCopiedByTheDevice)
{
    auto* const allocation = static_cast<std::byte*>(allocate(USMKind::Device));
    ASSERT_NE(allocation, nullptr);
    const std::byte written{0x5A};
    std::byte back{0};

    ASSERT_TRUE(static_cast<bool>(access_->write(K_DEVICE, allocation + K_BYTES - 1, &written, 1)));
    ASSERT_TRUE(static_cast<bool>(access_->read(K_DEVICE, &back, allocation + K_BYTES - 1, 1)));

    EXPECT_EQ(back, written);
    EXPECT_EQ(copies_.size(), 2u);
    allocator_->release(allocation, K_DEVICE);
}

/** @brief Tests that Host memory is copied on the calling thread, with no device round trip. */
TEST_F(Small_USMHostAccess, HostMemoryIsCopiedOnTheCallingThread)
{
    void* const allocation = allocate(USMKind::Host);
    ASSERT_NE(allocation, nullptr);
    const std::vector<std::byte> written = pattern();
    std::vector<std::byte> back(K_BYTES);

    ASSERT_TRUE(static_cast<bool>(access_->write(K_DEVICE, allocation, written.data(), K_BYTES)));
    ASSERT_TRUE(static_cast<bool>(access_->read(K_DEVICE, back.data(), allocation, K_BYTES)));

    EXPECT_EQ(back, written);
    EXPECT_TRUE(copies_.empty());
    allocator_->release(allocation, K_DEVICE);
}

/**
 * @brief Tests that memory the source does not know, a borrowed heap range, is copied here as well.
 */
TEST_F(Small_USMHostAccess, MemoryTheSourceDoesNotKnowIsCopiedOnTheCallingThread)
{
    std::vector<std::byte> heap(K_BYTES);
    const std::vector<std::byte> written = pattern();

    ASSERT_TRUE(static_cast<bool>(access_->write(K_DEVICE, heap.data(), written.data(), K_BYTES)));

    EXPECT_EQ(heap, written);
    EXPECT_TRUE(copies_.empty());
}

/** @brief Tests that a copy the device refuses comes back as an error with the device's words. */
TEST_F(Small_USMHostAccess, ACopyThatThrowsIsReturnedAsAnError)
{
    void* const allocation = allocate(USMKind::Device);
    ASSERT_NE(allocation, nullptr);
    source_->refuse_copies("the device is gone");
    const std::vector<std::byte> bytes = pattern();

    const Result<void> written = access_->write(K_DEVICE, allocation, bytes.data(), K_BYTES);

    ASSERT_FALSE(static_cast<bool>(written));
    EXPECT_NE(written.error().message.find("the device is gone"), std::string::npos);
    allocator_->release(allocation, K_DEVICE);
}

/** @brief Tests that a copy of no bytes succeeds without an address or a device round trip. */
TEST_F(Small_USMHostAccess, ACopyOfNoBytesTouchesNothing)
{
    EXPECT_TRUE(static_cast<bool>(access_->write(K_DEVICE, nullptr, nullptr, 0)));
    EXPECT_TRUE(copies_.empty());
}

/**
 * @brief Tests that the port reaches guarded Device memory outside a run, where a dereference
 *        faults.
 */
TEST(Small_USMHostAccessGuarded, GuardedDeviceMemoryIsReachedOutsideARun)
{
    const auto allocator = std::make_shared<USMAllocator>(
        make_guarded_usm_source(make_host_usm_source(), std::make_shared<GuardedDevicePages>()));
    USMHostAccess access(allocator);
    void* const allocation = allocator->allocate(USMRequest{USMKind::Device, K_BYTES, 0, 0});
    ASSERT_NE(allocation, nullptr);
    const std::vector<std::byte> written = pattern();
    std::vector<std::byte> back(K_BYTES);

    ASSERT_TRUE(static_cast<bool>(access.write(0, allocation, written.data(), K_BYTES)));
    ASSERT_TRUE(static_cast<bool>(access.read(0, back.data(), allocation, K_BYTES)));

    EXPECT_EQ(back, written);
    allocator->release(allocation, 0);
}
