/**************************************************************************/
/* transport_lifecycle.cpp                                                */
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
 * @file transport_lifecycle.cpp
 * @brief Defines TransportLifecycle.
 * @author Mustafa Garip
 * @see modules/extension/transport/README.md
 */

#include <SushiRuntime/transport/transport_lifecycle.hpp>

#include <utility>

namespace SushiRuntime
{
    namespace Distributed
    {
        TransportLifecycle::TransportLifecycle(std::string transport_name)
            : transport_name_(std::move(transport_name))
        {

        }

        TransportResult TransportLifecycle::start(const Opening& open)
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (was_started_)
                return TransportResult{
                    TransportStatus::AlreadyStarted,
                    transport_name_ + " was started before; a transport starts once"};
            was_started_ = true;
            if (phase_.load(std::memory_order_relaxed) != Phase::Idle)
                return TransportResult{TransportStatus::Failed,
                                       transport_name_ + " was stopped before it was started"};

            phase_.store(Phase::Running, std::memory_order_release);
            TransportResult result = open();
            if (!result.is_ok())
                phase_.store(Phase::Stopped, std::memory_order_release);
            return result;
        }

        void TransportLifecycle::stop(const Closing& close) noexcept
        {
            const std::lock_guard<std::mutex> lock(mutex_);
            if (phase_.exchange(Phase::Stopped, std::memory_order_acq_rel) == Phase::Running)
                close();
        }

        bool TransportLifecycle::is_running() const noexcept
        {
            return phase_.load(std::memory_order_acquire) == Phase::Running;
        }
    } // namespace Distributed
} // namespace SushiRuntime
