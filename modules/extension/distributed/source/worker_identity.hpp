/**************************************************************************/
/* worker_identity.hpp                                                    */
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
 * @file worker_identity.hpp
 * @brief Declares describe_worker(), what a worker tells its master about itself.
 * @author Mustafa Garip
 * @see modules/extension/distributed/README.md
 */

#pragma once

#include <cstdint>

#include <SushiRuntime/distributed/kernel_registry.hpp>
#include <SushiRuntime/distributed/worker_agent.hpp>
#include <SushiRuntime/machine/node_facts.hpp>
#include <SushiRuntime/wire/worker_registration.hpp>

namespace SushiRuntime
{
    namespace Internal::Coherence
    {
        class CostModel;
    }

    namespace Distributed
    {
        /**
         * @brief Returns the REGISTER of a worker.
         * @param topology The facts of the runtime's machine.
         * @param costs Prices the devices; null, or a device it does not price, reports no profile.
         * @param cache_budget The bytes the worker's cache may hold.
         */
        [[nodiscard]] Wire::WorkerRegistration
        describe_worker(const WorkerAgentOptions& options, const NodeFacts& topology,
                        const Internal::Coherence::CostModel* costs, const KernelRegistry& kernels,
                        std::uint64_t cache_budget);
    } // namespace Distributed
} // namespace SushiRuntime
