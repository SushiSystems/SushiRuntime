/**************************************************************************/
/* device_array.cuh                                                       */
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
 * @file device_array.cuh
 * @brief Declares DeviceArray, one array of device or managed memory every contender uses.
 * @author Mustafa Garip
 */

#pragma once

#include <cstddef>
#include <optional>
#include <string>
#include <utility>
#include <vector>

#include <cuda_runtime.h>

#include "cuda_failure.cuh"
#include "memory_kind.hpp"

namespace GraphRuntimes
{
    /** @brief Owns one array of cudaMalloc or cudaMallocManaged memory. */
    template <class T>
    class DeviceArray
    {
        public:
            DeviceArray() = default;

            DeviceArray(const DeviceArray&) = delete;

            DeviceArray& operator=(const DeviceArray&) = delete;

            /** @brief Takes the array of @p other, which is left empty. */
            DeviceArray(DeviceArray&& other) noexcept
                : data_(std::exchange(other.data_, nullptr))
            {

            }

            /** @brief Frees this array and takes the array of @p other. */
            DeviceArray& operator=(DeviceArray&& other) noexcept
            {
                if (this != &other)
                {
                    release();
                    data_ = std::exchange(other.data_, nullptr);
                }
                return *this;
            }

            ~DeviceArray()
            {
                release();
            }

            /**
             * @brief Allocates initial.size() elements of @p memory and copies @p initial in.
             * @return False, with the failure named in @p failure, when either call fails.
             */
            [[nodiscard]] bool assign(MemoryKind memory, const std::vector<T>& initial,
                                      std::string& failure)
            {
                release();
                const std::size_t bytes = initial.size() * sizeof(T);
                void* allocated = nullptr;
                const cudaError_t status = memory == MemoryKind::Device
                                               ? cudaMalloc(&allocated, bytes)
                                               : cudaMallocManaged(&allocated, bytes);
                if (!cuda_succeeded(status, "cudaMalloc", failure))
                    return false;
                data_ = static_cast<T*>(allocated);
                return cuda_succeeded(
                    cudaMemcpy(data_, initial.data(), bytes, cudaMemcpyDefault), "cudaMemcpy",
                    failure);
            }

            /** @brief Returns the array's address. */
            [[nodiscard]] T* data() const noexcept
            {
                return data_;
            }

            /**
             * @brief Copies @p count elements from @p offset back to the host.
             * @return Nothing, with the failure named in @p failure, when the copy fails.
             */
            [[nodiscard]] std::optional<std::vector<T>> download(std::size_t offset,
                                                                 std::size_t count,
                                                                 std::string& failure) const
            {
                std::vector<T> values(count);
                const cudaError_t status = cudaMemcpy(values.data(), data_ + offset,
                                                      count * sizeof(T), cudaMemcpyDefault);
                if (!cuda_succeeded(status, "cudaMemcpy", failure))
                    return std::nullopt;
                return values;
            }

        private:
            /** @brief Frees the array, if any. */
            void release() noexcept
            {
                if (data_ == nullptr)
                    return;
                // cudaFree fails only after a sticky device error, which a run has reported.
                static_cast<void>(cudaFree(data_));
                data_ = nullptr;
            }

            T* data_ = nullptr; /**< The array, or null. */
    };
} // namespace GraphRuntimes
