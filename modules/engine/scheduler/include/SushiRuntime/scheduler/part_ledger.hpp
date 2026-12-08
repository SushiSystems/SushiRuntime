/**************************************************************************/
/* part_ledger.hpp                                                        */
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
 * @file part_ledger.hpp
 * @brief Declares PartLedger, the records the parts of a run's split nodes left at their reap.
 * @see modules/engine/scheduler/README.md
 * @author Mustafa Garip
 */

#pragma once

#include <mutex>
#include <vector>

#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/task/part_record.hpp>

namespace SushiRuntime
{
    namespace Internal::Scheduler
    {
        /**
         * @brief Holds the PartRecord of every part reaped since the last take().
         *
         * Workers reap split nodes at once, so each record takes the ledger's lock: once per part, never per element.
         */
        class SUSHIRUNTIME_API PartLedger final
        {
            public:
                /** @brief Keeps @p record. */
                void record(const Internal::Graph::PartRecord& record);

                /** @brief Returns the records kept since the last take(), in reap order, and keeps none. */
                [[nodiscard]] std::vector<Internal::Graph::PartRecord> take();

            private:
                /// @brief Guards records_.
                std::mutex mutex_;

                /// @brief The records kept since the last take().
                std::vector<Internal::Graph::PartRecord> records_;
        };
    } // namespace Internal::Scheduler
} // namespace SushiRuntime
