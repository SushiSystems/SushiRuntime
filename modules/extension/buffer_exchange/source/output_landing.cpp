/**************************************************************************/
/* output_landing.cpp                                                     */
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
 * @file output_landing.cpp
 * @brief Defines refused_write, shared by every OutputLanding.
 * @author Mustafa Garip
 * @see modules/extension/buffer_exchange/README.md
 */

#include <SushiRuntime/buffer_exchange/output_landing.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        ChunkStatus refused_write(BufferAccessStatus status, LandingContext& context) noexcept
        {
            if (status == BufferAccessStatus::Stale)
            {
                context.stale_writebacks.fetch_add(1, std::memory_order_relaxed);
                return ChunkStatus::Stale;
            }
            if (status == BufferAccessStatus::Gone)
                return ChunkStatus::Gone;
            return ChunkStatus::Malformed;
        }
    } // namespace Distributed
} // namespace SushiRuntime
