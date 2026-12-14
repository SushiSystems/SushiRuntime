# Repository hygiene

| ID | Pri | State | Title | Done when | Blocked by | Source | Origin | Opened |
| --- | --- | --- | --- | --- | --- | --- | --- | --- |
| B-55 | P2 | open | Bring the ignore rules up to date | `.gitignore` drops `dependencies/` and `docs/html` and names `.superpowers/`, `.pytest_cache/` and `.venv/` |  |  |  | 2026-10-19 |
| B-56 | P2 | open | Configure from the build folder | `cli/sushiruntime/services/project.py` runs the configure and compile steps with the build folder as working directory, so no probe file lands in the root |  |  |  | 2026-10-19 |
| B-63 | P2 | unmeasured | Run the GPU detection's acceptance on a CUDA machine | `sr build` reports `SR_GPU_BACKEND_RESOLVED=cuda` and the NVIDIA topology test runs and passes |  |  |  | 2026-10-19 |
| B-64 | P2 | open | Take the build environment from sushicore | `cli/sushiruntime/` sets its build environment through `sushicore.build_env`, not a copy of it in `env.py` |  |  |  | 2026-10-19 |
| B-86 | P2 | open | Check the test budget settings in this repository | tools/tests/test_test_budget_settings.py runs here without skipping and its helpers live outside the test file |  |  |  | 2026-11-06 |
| B-225 | P3 | open | Drop the _ENV_OVERRIDES known finding once sushicore sees names its protocols read | check_unlinked passes on cli/sushiruntime/config.py with no known finding |  | `cli/sushiruntime/config.py` |  | 2026-12-14 |
