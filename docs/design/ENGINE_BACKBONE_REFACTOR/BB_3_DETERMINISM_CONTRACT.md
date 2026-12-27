# Phase 4: Determinism contract, flags, fp64, conformance

Before this phase three defects undermined the property the runtime sells (P3).

**1. The flag policy contradicted the API.** `cmake/CompilerWarnings.cmake` applied
`-march=native` (Linux) and `/fp:fast /arch:AVX2` in Release (Windows) to every target in the tree
through directory-scope `link_libraries`, a consumer's own units included. `/fp:fast` licenses
reassociation, so the fixed-order reduction's host folds could differ between two builds of the same
source, while the engine compiled itself with `-fno-fast-math -ffp-contract=off`. The fix:
- Perf/arch flags move off the global interface. `sushiruntime_warnings` keeps warnings; a separate
  **PRIVATE** `sushiruntime_perf` target carries `-O3` and any `-march`; `-march=native` becomes an
  opt-in dev flag (`SR_NATIVE_ARCH=ON`, default OFF), never a default a shipped binary inherits.
- `/fp:fast` is deleted from Release. A new `SR_DETERMINISTIC_FP` (default **ON**, matching the
  primary consumer) pins `-ffp-contract=off` and forbids fast-math on every TU the runtime
  compiles; the flag is exported so consumer TUs (which instantiate the kernels) inherit the
  same contract. Batch users who want fast math opt out per the usual "sim is the default"
  posture.

**2. fp64 was assumed, never checked.** The engine's `Scalar` is unconditionally double, and no
device-selection path checked `sycl::aspect::fp64`, so a device without fp64 failed inside a kernel
launch with a driver-shaped error. The fix: `HardwareFilterConfig` gains `require_fp64` (engine sets it);
discovery filters non-conforming devices out with a log line, and `Runtime::create` reports
clearly when the filter empties the device list (composes with phase 6's `try_create`).

**3. The conformance suite tested the primitive, not the machine.** The reduction's test varied the
worker count; nothing did so for a full graph replay, and the engine's own requirement, a byte-equal
replay with the runtime's worker count varied, had no test on either side. The fix, runtime-side so every
consumer inherits it: a determinism conformance suite that runs a physics-shaped graph (late-bound
sizes, reduce, host nodes) for K steps at worker counts {1, 2, max}, rebalancer off, and asserts
byte equality of every output buffer. Phase 3's `worker_count` knob is what makes this expressible.

**Proof.** The conformance suite exists and is red if `/fp:fast` is restored (verified by
temporarily restoring it); a `require_fp64` runtime on a POCL lane still constructs (POCL reports
fp64); the flags a consumer inherits from the exported target are exactly:
`-fsycl`, include dirs, `SR_DETERMINISTIC_FP`-derived FP flags, and nothing else (asserted by a
consumer-side CMake test in phase 5).
