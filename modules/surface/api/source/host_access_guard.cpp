/**************************************************************************/
/* host_access_guard.cpp                                                  */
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
 * @file host_access_guard.cpp
 * @brief Implements report_access_during_run(), the check a debug build runs on every host access.
 * @author Mustafa Garip
 * @see modules/surface/api/include/SushiRuntime/api/data/README.md
 */

#include <SushiRuntime/api/data/host_access_guard.hpp>

#include <optional>
#include <string>

#include <SushiRuntime/api/api_log_category.hpp>
#include <SushiRuntime/context_access/context_access.hpp>
#include <SushiRuntime/core/error.hpp>
#include <SushiRuntime/core/error_translation.hpp>
#include <SushiRuntime/core/result.hpp>
#include <SushiRuntime/execution/runs_in_flight.hpp>
#include <SushiRuntime/execution/runtime_context.hpp>
#include <SushiRuntime/log/logger.hpp>
#include <SushiRuntime/task/run_work_scope.hpp>

namespace SushiRuntime
{
    namespace Detail
    {
        namespace
        {
            /** @brief Returns the writer's graph, then its node or a State's rule. */
            std::string describe_writer(const Internal::Execution::WriterInFlight& writer)
            {
                std::string text = "graph " + std::to_string(writer.graph_id);
                if (!writer.graph_label.empty())
                    text += " '" + writer.graph_label + "'";
                return text + (writer.node.empty() ? std::string(" (a State rule)")
                                                   : " (node '" + writer.node + "')");
            }
        } // namespace

        void report_access_during_run(const ContextHandle& context, const HostAccess& access,
                                      CallSite site) noexcept
        {
            using Internal::Execution::HostTouch;
            using Internal::Execution::RuntimeContext;
            if (!context || access.count == 0)
                return;
            // A loop over a buffer comes here once per element, nearly always with no run listed.
            RuntimeContext& runtime = Internal::ContextAccess::context(context);
            if (runtime.runs_in_flight().is_empty())
                return;
            // The graph orders what a node's own body touches.
            if (Internal::Graph::RunWorkScope::is_open())
                return;
            const Result<void> checked = translate_exceptions([&runtime, &access, site]()
            {
                const std::optional<Internal::Execution::WriterInFlight> writer =
                    runtime.runs_in_flight().first_conflict(
                        HostTouch{access.buffer, access.state_view, site.file, site.line},
                        runtime.execution_engine());
                if (!writer)
                    return;
                SR_LOG_ERROR(K_API_LOG_CATEGORY,
                             "{}:{}: {} touches {} elements from {} of buffer {} generation {} at "
                             "{} while {} writes it; the access goes on and may read a "
                             "half-written value. Wait for the run, or keep a value read while a "
                             "graph runs in Residency::Host.",
                             site.file, site.line, access.call, access.count, access.first,
                             access.buffer.slot(), access.buffer.generation(), access.address,
                             describe_writer(*writer));
            });
            if (!checked)
                SR_LOG_WARN(K_API_LOG_CATEGORY,
                            "{}:{}: {} was not checked against the runs in flight ({}); the access "
                            "goes on.",
                            site.file, site.line, access.call, checked.error().message);
        }
    } // namespace Detail
} // namespace SushiRuntime
