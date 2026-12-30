# settings.py
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.
"""Holds the settings of one repository that the shared checkers read.

The settings run of sushisystems-tooling adds a setting this file lacks and never changes one it holds.
"""

from __future__ import annotations

K_TIER_ORDER: tuple[str, ...] = ("foundation", "platform", "engine", "surface", "extension")
K_DOMAIN_TIERS: tuple[str, ...] = ()
K_SAME_TIER_EDGES: frozenset[tuple[str, str]] = frozenset()
K_MODULE_FUNCTION = "sushiruntime_add_module"
K_PUBLIC_DEPENDS = "DEPENDS"
K_PRIVATE_DEPENDS = "PRIVATE_DEPENDS"
K_PRIVATE_DEPENDS_ALSO: tuple[str, ...] = ()
K_INTERNAL_MARK = "INTERNAL"
K_CLOSED = False
K_MACRO_PREFIXES: tuple[str, ...] = ()
K_LOG_PREFIX = "SR"
K_CONSOLE_PATHS: tuple[str, ...] = (
    "cli",
    "modules/foundation/core/source/assert.cpp",
    "modules/foundation/measurement/include/SushiRuntime/measurement/measurement.hpp",
    "modules/extension/distributed/source/worker_main.cpp",
)
K_DESIGN_TOPICS = True
K_UMBRELLA_HEADERS: tuple[str, ...] = (
    "modules/surface/api/include/SushiRuntime/sushiruntime.hpp",
    "modules/surface/api/include/SushiRuntime/sushiruntime_testing.hpp",
    "modules/surface/api/include/SushiRuntime/api/fluent.hpp",
)
K_UMBRELLA_INCLUDE_NAMES: tuple[str, ...] = (
    "SushiRuntime/sushiruntime.hpp",
    "SushiRuntime/sushiruntime_testing.hpp",
    "SushiRuntime/api/fluent.hpp",
    "SushiLog/SushiLog.hpp",
    "SushiProfiler/SushiProfiler.hpp",
)
K_UMBRELLA_USERS: tuple[str, ...] = (
    "applications/examples/**",
    "tests/surface/api/compile_sushiruntime.cpp",
    "tests/surface/api/compile_sushiruntime_testing.cpp",
    "tests/package/**",
)
K_UMBRELLA_PUBLIC: tuple[str, ...] = (
    "modules/surface/api/include/**/*.hpp",
    "modules/foundation/core/include/**/*.hpp",
)
K_UMBRELLA_EXCLUDED: tuple[str, ...] = (
    # The node emitters, callable traits, fault record and step machinery behind the fluent templates.
    "modules/surface/api/include/SushiRuntime/api/detail/**",
    # The storage classes a Buffer keeps its memory behind; a consumer holds a Buffer, never a storage.
    "modules/surface/api/include/SushiRuntime/api/data/*_storage.hpp",
    # The check a debug build makes on a host access, called by Buffer and State alone.
    "modules/surface/api/include/SushiRuntime/api/data/host_access_guard.hpp",
    # The predicates that check a buffer or State request before it is made.
    "modules/surface/api/include/SushiRuntime/api/data/request_checks.hpp",
    # The classes a graph and a region are built from; a consumer calls them through Graph and Region.
    "modules/surface/api/include/SushiRuntime/api/graph/plumbing/**",
    # The log category of the api module, which only its own sources log through.
    "modules/surface/api/include/SushiRuntime/api/api_log_category.hpp",
    # Detail-namespace helpers of the core headers: the allocation owner, the exception translator and the cancel signal.
    "modules/foundation/core/include/SushiRuntime/core/allocation.hpp",
    "modules/foundation/core/include/SushiRuntime/core/cancel_signal.hpp",
    "modules/foundation/core/include/SushiRuntime/core/error_translation.hpp",
    # Plumbing the runtime is built from: bit queries, size constants, the inline callable, the symbol macros and the id typedef.
    "modules/foundation/core/include/SushiRuntime/core/bit.hpp",
    "modules/foundation/core/include/SushiRuntime/core/common.hpp",
    "modules/foundation/core/include/SushiRuntime/core/delegate.hpp",
    "modules/foundation/core/include/SushiRuntime/core/export.hpp",
    "modules/foundation/core/include/SushiRuntime/core/strong_id.hpp",
)
K_FOLDER_CEILING = 60
K_CLOSED_GRACE_DAYS = 0
K_ARCHIVE_UNTRACKED = True

K_TOOLING_PACKAGE = 'sushicore'
K_TOOLING_MINIMUM_VERSION = '0.32.4'
K_TOOLING_SIBLING_SOURCE = 'sushicore/source'
K_LICENSE_PROJECT = 'SushiRuntime'
K_LICENSE_HOLDER = 'Mustafa Garip & Sushi Systems'
K_LICENSE_COMPANY = 'Sushi Systems'
K_LICENSE_SITE = 'https://sushisystems.io'
K_LICENSE_OPEN_LINES = ('Licensed under the Apache License 2.0. See LICENSE.',)
K_LICENSE_CLOSED_LINES = ('All rights reserved. No licence is granted.',)
K_LICENSE_OPEN_BOX_LINES = ('Licensed under the Apache License, Version 2.0 (the "License"); you', 'may not use this file except in compliance with the License. You may', 'obtain a copy of the License at', '', '    https://www.apache.org/licenses/LICENSE-2.0', '', 'Unless required by applicable law or agreed to in writing, software', 'distributed under the License is distributed on an "AS IS" BASIS,', 'WITHOUT WARRANTIES OR CONDITIONS OF ANY KIND, either express or', 'implied. See the License for the specific language governing', 'permissions and limitations under the License.')
K_LICENSE_CLOSED_BOX_LINES = ('All rights reserved.', '', 'This file is proprietary and confidential. No licence is granted.', 'Copying, modifying, distributing or using it, in whole or in part,', 'requires prior written permission from Sushi Systems.')
K_LOGGER_MACRO_PREFIX = 'SL'
K_LOGGER_NAMESPACE = 'SushiLog'
K_LOGGER_C_PREFIX = 'sl_'
K_MODULE_MANIFEST = 'sushi-module.toml'
K_MODULE_DEPENDENCY_FILE = 'cli/sushistack.deps.toml'
K_MODULE_HEADINGS = ('## Standalone', '## With SushiHub')
K_MODULE_WORKSPACE_READ = '\\bhub (?:install|add|link|doctor|status|pin)\\b|SUSHISTACK_HOME|\\.sushistack\\b|workspace\\.toml'

# The time limits of the testing skill, read by the budget reader of sushicore.testing.
K_TEST_TIMES: dict[str, float] = {
    "small_test_s": 0.1,
    "medium_test_s": 5,
    "large_test_s": 30,
    "pre_merge_s": 600,
}
