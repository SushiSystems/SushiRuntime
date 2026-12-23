/**************************************************************************/
/* sink_part_end.hpp                                                      */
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
 * @file sink_part_end.hpp
 * @brief Declares SinkPartEnd, the PartEnd that hands a part's end to the scheduler's PartSink.
 * @author Mustafa Garip
 * @see modules/extension/offload_coordination/README.md
 */

#pragma once

#include <atomic>
#include <cstddef>

#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/export.hpp>
#include <SushiRuntime/task/part_sink.hpp>
#include <SushiRuntime/pending_tasks/part_end.hpp>

namespace SushiRuntime
{
    namespace Distributed
    {
        /**
         * @brief Passes each end of a part to the call of the same name on the PartSink bound
         *        last. It owns no lock; the sink is stored atomically.
         */
        class SUSHIRUNTIME_API SinkPartEnd final : public PartEnd
        {
            public:
                /** @brief Stores the sink each call goes to; the sink outlives every task that names this end. */
                void bind(Internal::Graph::PartSink& sink) noexcept;

                /** @brief Returns the bound sink, or null before bind(). */
                [[nodiscard]] Internal::Graph::PartSink* sink() const noexcept;

                /** @brief Calls PartSink::complete_part(); requires a bound sink. */
                void complete(Internal::Graph::Node& node) override;

                /** @brief Calls PartSink::rerun_part(); requires a bound sink. */
                void rerun(Internal::Graph::Node& node, std::size_t part) override;

                /** @brief Calls PartSink::fail_part(); requires a bound sink. */
                void fail(Internal::Graph::Node& node, Error error) override;

            private:
                /// @brief Takes each part's end; null until bind().
                std::atomic<Internal::Graph::PartSink*> sink_{nullptr};
        };
    } // namespace Distributed
} // namespace SushiRuntime
