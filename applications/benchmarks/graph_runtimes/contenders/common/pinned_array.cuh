/**************************************************************************/
/* pinned_array.cuh                                                       */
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
 * @file pinned_array.cuh
 * @brief Declares PinnedArray, one array of pinned host memory that the host writes for kernels.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <string>

#include <cuda_runtime.h>

#include "cuda_failure.cuh"

namespace GraphRuntimes
{
    /** @brief Owns one array of cudaMallocHost memory, which kernels read over the bus. */
    template <class T>
    class PinnedArray
    {
        public:
            PinnedArray() = default;

            PinnedArray(const PinnedArray&) = delete;

            PinnedArray(PinnedArray&&) = delete;

            PinnedArray& operator=(const PinnedArray&) = delete;

            PinnedArray& operator=(PinnedArray&&) = delete;

            ~PinnedArray()
            {
                release();
            }

            /**
             * @brief Allocates @p count elements without setting them.
             * @return False, with the failure named in @p failure, when the call fails.
             */
            [[nodiscard]] bool allocate(std::size_t count, std::string& failure)
            {
                release();
                void* allocated = nullptr;
                if (!cuda_succeeded(cudaMallocHost(&allocated, count * sizeof(T)),
                                    "cudaMallocHost", failure))
                    return false;
                data_ = static_cast<T*>(allocated);
                return true;
            }

            /** @brief Returns the array's address, the same on the host and in a kernel. */
            [[nodiscard]] T* data() const noexcept
            {
                return data_;
            }

        private:
            /** @brief Frees the array, if any. */
            void release() noexcept
            {
                if (data_ == nullptr)
                    return;
                // cudaFreeHost fails only after a sticky device error, which a run has reported.
                static_cast<void>(cudaFreeHost(data_));
                data_ = nullptr;
            }

            T* data_ = nullptr; /**< The array, or null. */
    };
} // namespace GraphRuntimes
