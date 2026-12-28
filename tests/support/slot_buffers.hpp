/**************************************************************************/
/* slot_buffers.hpp                                                       */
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
 * @file slot_buffers.hpp
 * @brief Holds a counter buffer a late-bound slot may name and one it may not.
 * @see tests/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/api/data/buffer.hpp>
#include <SushiRuntime/api/data/device_index.hpp>
#include <SushiRuntime/api/data/residency.hpp>
#include <SushiRuntime/api/runtime/runtime.hpp>

namespace TestSupport
{

/** @brief Holds the counter buffers a test of the slot checks names. */
struct SlotBuffers
{
    /** @brief One element the runtime places, which has no address. */
    SushiRuntime::Buffer<std::uint32_t> planned;
    SushiRuntime::Buffer<std::uint32_t> host;    /**< Four elements in host memory. */
};

/** @brief Allocates a SlotBuffers from @p runtime, the host buffer on device 0. */
[[nodiscard]] inline SlotBuffers make_slot_buffers(SushiRuntime::Runtime& runtime)
{
    using SushiRuntime::DeviceIndex;
    using SushiRuntime::Residency;
    return SlotBuffers{
        runtime.buffer<std::uint32_t>(1, Residency::Planned).value(),
        runtime.buffer<std::uint32_t>(4, DeviceIndex{0}, Residency::Host).value()};
}

} // namespace TestSupport
