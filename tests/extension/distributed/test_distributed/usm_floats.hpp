/**************************************************************************/
/* usm_floats.hpp                                                         */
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
 * @file usm_floats.hpp
 * @brief Declares USMFloats, shared memory a test's cluster can borrow, and its checks.
 * @see tests/extension/distributed/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <algorithm>
#include <cmath>
#include <cstddef>
#include <stdexcept>
#include <vector>

#include <gtest/gtest.h>
#include <sycl/sycl.hpp>

#include <SushiRuntime/core/span.hpp>
#include <SushiRuntime/handle/global_handle.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>
#include <SushiRuntime/distributed/buffer_view.hpp>

#include "support/borrowed_allocation.hpp"
#include "support/runtime_environment.hpp"

namespace DistributedTests
{
    using namespace SushiRuntime;
    using namespace SushiRuntime::Distributed;

    /** @brief Holds the tolerance of every float comparison; see README.md. */
    inline constexpr float K_TOLERANCE = 0.0f;

    /** @brief Holds the value an output holds before any task wrote it. */
    inline constexpr float K_UNWRITTEN = -1.0f;

    /**
     * @brief Owns one shared USM allocation of floats on a queue.
     */
    class USMFloats final
    {
        public:
            /**
             * @brief Allocates @p count floats of @p value on a queue of the program's runtime.
             * @throws std::runtime_error When the device gives no memory.
             */
            USMFloats(sycl::queue& queue, std::size_t count, float value)
                : USMFloats(TestSupport::RuntimeEnvironment::runtime(), queue, count, value)
            {
            }

            /**
             * @brief Allocates @p count floats of @p value on a queue of @p runtime and borrows
             *        them in it.
             * @throws std::runtime_error When the device gives no memory.
             */
            USMFloats(Runtime& runtime, sycl::queue& queue, std::size_t count, float value)
                : queue_(queue), data_(sycl::malloc_shared<float>(count, queue)), count_(count),
                  borrow_(runtime, data_, count * sizeof(float))
            {
                if (data_ == nullptr)
                    throw std::runtime_error("sycl::malloc_shared returned null for a test buffer");
                std::fill_n(data_, count_, value);
            }

            /** @brief Frees the allocation. */
            ~USMFloats()
            {
                sycl::free(data_, queue_);
            }

            USMFloats(const USMFloats&) = delete;
            USMFloats& operator=(const USMFloats&) = delete;
            USMFloats(USMFloats&&) = delete;
            USMFloats& operator=(USMFloats&&) = delete;

            /** @brief Sets element i to @p step times i. */
            void ramp(float step)
            {
                for (std::size_t index = 0; index < count_; ++index)
                    data_[index] = step * static_cast<float>(index);
            }

            /** @brief Sets every element to @p value. */
            void fill(float value)
            {
                std::fill_n(data_, count_, value);
            }

            /** @brief Returns the base address. */
            [[nodiscard]] float* data() const noexcept
            {
                return data_;
            }

            /** @brief Returns the handle the runtime names the allocation by. */
            [[nodiscard]] GlobalHandle handle() const noexcept
            {
                return borrow_.handle();
            }

            /** @brief Returns the number of elements. */
            [[nodiscard]] std::size_t count() const noexcept
            {
                return count_;
            }

            /** @brief Returns the size of the allocation in bytes. */
            [[nodiscard]] std::size_t size_bytes() const noexcept
            {
                return count_ * sizeof(float);
            }

            /** @brief Returns the allocation as the view a kernel receives. */
            [[nodiscard]] BufferView view() const noexcept
            {
                return BufferView{data_, size_bytes()};
            }

        private:
            /// @brief The queue the allocation belongs to.
            sycl::queue& queue_;

            /// @brief The base address.
            float* data_;

            /// @brief The number of elements.
            std::size_t count_;

            /// @brief Holds the borrow that gives the allocation its handle.
            TestSupport::BorrowedAllocation borrow_;
    };

    /**
     * @brief Expects every element to equal what @p expected returns for its index, and
     *        reports only the first one that does not.
     */
    template <typename Element, typename Expected>
    void expect_elements(const Element* actual, std::size_t count, Expected expected)
    {
        for (std::size_t index = 0; index < count; ++index)
        {
            const Element wanted = static_cast<Element>(expected(index));
            if (std::abs(actual[index] - wanted) <= static_cast<Element>(K_TOLERANCE))
                continue;

            ADD_FAILURE() << "element " << index << " is " << actual[index] << ", expected "
                          << wanted;
            return;
        }
    }

    /** @brief Expects out[i] == a[i] + b[i] for every element. */
    inline void expect_sum(const USMFloats& out, const USMFloats& a, const USMFloats& b)
    {
        const float* left = a.data();
        const float* right = b.data();
        expect_elements(out.data(), out.count(),
                        [left, right](std::size_t index) { return left[index] + right[index]; });
    }

    /** @brief Returns the bytes of a float vector as a chunk carries them. */
    inline span<const std::byte> bytes_of(const std::vector<float>& values)
    {
        return span<const std::byte>(reinterpret_cast<const std::byte*>(values.data()),
                                     values.size() * sizeof(float));
    }
} // namespace DistributedTests
