# core

Types every other module uses: owned allocations, assertions, errors, results, reference counting, the intrusive pointer, spans,
strong ids, bit helpers, the export macro and the version.

It depends on the C++ standard library and on no other module of the repository.

## Public entry points

The twenty-six public headers under `include/SushiRuntime/core/`:

| Header | What it declares |
| --- | --- |
| `allocation.hpp` | `Detail::Allocation`, a move-only owner of an address and its size, and `Detail::AllocationOwner`, the interface that releases the address |
| `assert.hpp` | `SR_ASSERT`, `SR_VERIFY` and `SR_FATAL`, `AssertionFailure`, `AssertionHandler`, `AssertionHandlerSlot`, `set_assertion_handler()` and `fail_assertion()` |
| `bit.hpp` | `popcount_u64` and `countr_zero_u64`, two 64-bit bit queries for the C++17 baseline |
| `capture_fingerprint.hpp` | `Detail::CaptureFingerprint`, the type and bytes a kernel's command group submits, so two equal fingerprints submit equal work; one that cannot read its capture equals none |
| `cancel_signal.hpp` | `Detail::CancelSignal`, whether a run was cancelled: any thread sets it, a reader pays one atomic load |
| `clock.hpp` | `Clock`, the port every timed part reads in nanoseconds, with `SteadyClock`, which reads the steady clock, `ManualClock`, which a test advances, and `steady_time()`, a reading as a `std::chrono::steady_clock` point |
| `common.hpp` | The size constants `K_CACHE_LINE_SIZE`, `K_MAX_NUMA_NODES`, `K_MAX_WORKER_THREADS` and `K_DEFAULT_ALIGNMENT` |
| `delegate.hpp` | `Delegate`, a move-only callable stored inline, with no heap allocation |
| `determinism.hpp` | `Determinism`, the contract a recorder states for a node's result: `Unstated`, `Bitwise`, `Tolerant` or `Cosmetic` |
| `error.hpp` | `ErrorCode`, its `to_string` overload and `Error` |
| `error_translation.hpp` | `Detail::translate_exceptions`, which calls a function and returns what it throws as an `Error` |
| `executor.hpp` | `Executor`, the port a part that runs jobs takes them through: `post()` and `run_one()` |
| `export.hpp` | `SUSHIRUNTIME_API`, `SR_API` and `SR_TYPE_API`, the symbol visibility macros |
| `node_cost.hpp` | `NodeCost`, the operations, bytes read, bytes written, `OperationKind` and `NodeDType` a caller states one dispatch of a node does, `NodeDType` and `dtype_name()` |
| `operation_id.hpp` | `OperationID`, the 32-bit FNV-1a hash of an operation's name, and the `_op` literal in `Literals` |
| `operation_kind.hpp` | `OperationKind`, the 32-bit FNV-1a hash of a consumer-named class of work, the shared kinds in `OperationKinds` and the `_kind` literal in `Literals` |
| `placement_class.hpp` | `PlacementClass`, the 32-bit FNV-1a hash of a dotted class name with the hash of each of its prefixes, and the `_class` literal in `Literals` |
| `recording_allocation_owner.hpp` | `Detail::RecordingAllocationOwner`, the `AllocationOwner` for tests that appends each address it releases to a vector |
| `ref_counted.hpp` | `RefCounted`, the intrusive reference count that `sushi_ptr` manages |
| `result.hpp` | `Result<T, E>`, which holds a value or an error, and `ErrorWrapper` with `make_error` |
| `seeded_executor.hpp` | `SeededExecutor`, the `Executor` that runs posted jobs one at a time on the calling thread in an order a seed fixes, so a test replays a schedule from its seed |
| `span.hpp` | `span`, a non-owning view of contiguous elements, with conversions to and from `std::span` from C++20 |
| `strong_id.hpp` | `StrongID`, an integer identifier that is distinct per tag, with a `std::hash` specialisation |
| `sushi_ptr.hpp` | `sushi_ptr` and `make_sushi`, the intrusive smart pointer and its factory, with a `std::hash` specialisation |
| `thread_pool_executor.hpp` | `ThreadPoolExecutor`, the `Executor` that runs posted jobs on threads it owns, oldest first, with `wait_idle()` |
| `version.hpp` | The version macros, `Version`, `runtime_version()`, `runtime_version_string()`, `version_matches()` (two forms) and `require_matching_version()` |
| `work_sharing.hpp` | `WorkSharing`, `Off`, `Time` or `Energy`: whether a runtime cuts nodes across devices and what a cut must lower |

The sections below record why the code is the way it is. Each one is named after a header and the
symbol or passage it explains, and that header's file block cites this page.

## node_cost.hpp

### NodeCost

`NodeCost` carries what a caller counts of one dispatch of a node: `operations`, `read_bytes`,
`written_bytes`, an `OperationKind` and a `NodeDType` (`f32`, `f16`, `bf16`, `i8`, or unstated).
A caller states it as an `std::optional<NodeCost>` in `NodeOptions::cost`. Absent means the caller
stated nothing; a stated cost may hold zeros, since a data-movement node does no arithmetic and
moves real bytes. Reads and writes are apart because a partitioner charges each to a different
space; `moved_bytes()` is their sum. The runtime carries the figures to the node table of the plan
and to the profiling records; a cost model keys a throughput on the kind. `NodeCost` is trivially
copyable. `dtype_name()` returns the spelling a record carries, or null for an unstated type.

## operation_kind.hpp

### OperationKind

An `OperationKind` is built from a name, as an `OperationID` is: the 32-bit FNV-1a hash of it. The
consumer names its kinds and the runtime holds no list of them, since the runtime knows no math.
`OperationKinds` holds three any consumer may share: `K_GENERIC` (the default, value 0, which takes
a device's base throughput), `K_MEMORY_BOUND` and `K_COMPUTE_BOUND`.

## allocation.hpp

### Allocation

An Allocation owns an address, its byte count and the AllocationOwner that releases the address
once, when the Allocation is reset or destroyed. It is move-only and header-only. An Allocation
with no owner releases nothing; a Buffer over borrowed memory holds one, so the memory stays with
its real owner. It sits in `core` under `Detail` because `Buffer`, a public header, holds one by
value and may not include an internal module.

## recording_allocation_owner.hpp

### RecordingAllocationOwner

RecordingAllocationOwner is an AllocationOwner for tests. It appends each address it is asked to
release to a vector the caller owns, in call order, and frees nothing. The vector must outlive the
owner.

## assert.hpp

### SR_ASSERT, SR_VERIFY and SR_FATAL

The three macros are for a rule the caller broke, which no return value can report usefully.
`SR_VERIFY` checks its condition in every build. `SR_ASSERT` checks it where
`SR_ENABLE_ASSERTIONS` is 1, which is the default without `NDEBUG`; elsewhere the condition is
not evaluated. `SR_FATAL` has no condition. A check on a path that runs once per recorded node
or once per call is an `SR_VERIFY`; `SR_ASSERT` is for a check inside a loop over elements or
tasks.

A failed check builds an `AssertionFailure` with the text of the condition, the message, the file
and the line, and passes it to `fail_assertion()`. The message expression is evaluated only then.

### The handler

`fail_assertion()` calls the installed handler and then `std::abort()`. A handler that returns
does not keep the process alive. The default handler writes one line to standard error.
`set_assertion_handler()` installs another, such as one that writes to the consumer's log, and
returns the one it replaced; a null argument restores the default. The handler lives in an
`AssertionHandlerSlot`, an atomic pointer with `exchange()` and `report()`; the process keeps one
slot for `set_assertion_handler()` and `fail_assertion()`. `report()` calls the held handler and
returns, so code that owns a slot sees a failure reported without the process stopping.
`Runtime::create` installs a handler that logs the failure at
`FATAL` through SushiLog and then calls the one it replaced (`api/detail/assertion_logging.hpp`);
`core` itself depends on no logger.

## bit.hpp

### C++17 stand-ins

bit.hpp holds bit helpers that stand in for C++20 \<bit> (std::popcount and std::countr_zero) on the
C++17 baseline. The std:: versions come back when the standard is raised;
docs/backlog/README.md lists that under "C++ standard migration".

## cancel_signal.hpp

### CancelSignal

An engine's `cancel()` sets it and `reset_cancellation()` clears it; a step loop takes the
reference from `ExecutionEngine::cancel_signal()` once per run and reads it before each step or
launch. Asking the engine each time cost 35 to 38 ns a step: a virtual call, a call into the
scheduler's library and three pointers to the atomic.

## common.hpp

### Size constants

`K_CACHE_LINE_SIZE` is the alignment of per-worker and per-thread state in the dependency tracker,
the task scheduler, its work-stealing deque and epoch reclamation. `K_MAX_WORKER_THREADS` bounds the
scheduler's worker arrays, and `K_MAX_NUMA_NODES` bounds the per-node cursors in
`device_queue_set.cpp`. `K_DEFAULT_ALIGNMENT` has no reader in this repository; the memory plan of
SushiAI reads it.

The header declares no alias of the `SushiRuntime` namespace. A consumer that wants `sr::` writes
`namespace sr = SushiRuntime;` in its own source.

## delegate.hpp

### Why Delegate exists

Delegate is a move-only, allocation-free, type-erased callable that replaces std::function for the
runtime's stored closures.

The runtime stores user callables that are polled every step (late-binding predicates, per-step
updaters) and replay closures built once per add(). Using std::function for these costs a heap
allocation per stored closure and drags in RTTI and target() machinery the runtime never uses.
Delegate erases the callable into a fixed inline buffer with a hand-written three-entry vtable, so
it never touches the heap. A capture that does not fit is a compile error, not a silent allocation.

### Delegate

A Delegate holds any callable matching `R(Args...)` whose size and alignment fit the inline storage.
The callable is relocated, not reference-counted, so the Delegate owns it outright and frees it on
destruction. Unlike std::function it is move-only (a stored closure has one owner) and never
allocates: a target too large for `Capacity` fails a static_assert instead of spilling to the heap.
A default-constructed Delegate is empty; calling an empty Delegate is a precondition violation,
asserted in debug builds. When `R` is `void`, a callable with any return type is accepted, and its
result is discarded.

### Delegate(F&&)

The converting constructor move-constructs the decayed callable into the inline buffer and binds the
static vtable for its type. The size and alignment fit is enforced at compile time, so the
constructor never allocates and never fails. The callable must also have a noexcept move
constructor, because the vtable's relocation is noexcept; a callable that does not fails a
static_assert.

### vtable_for

vtable_for() gives one shared vtable instance per target type. It reaches the instance through a
function-local static, so it needs no out-of-line definition and has a single address across
translation units.

## determinism.hpp

### Determinism

Determinism names the contract a recorder states for a node's result. `Bitwise` means the result
repeats bit for bit on the same hardware. `Tolerant` means it agrees within a tolerance the
recorder states, and `Cosmetic` means it only has to look right. `Unstated` means the recorder said
nothing; it is the value 0, so a value-initialised field states nothing too. The type is one byte.

The runtime stores the contract on the node and reports it in PlanNode. It schedules, places and
checks nothing by it. A library above the runtime reads it to tell a reader of the plan whether a
result must repeat exactly.

## error.hpp

### ErrorCode and Error

`ErrorCode` is a `std::uint8_t` enumeration with one code per failure class, and `to_string` returns
the spelling of the enumerator, or "Unknown" for a number outside the enumeration. `Error` pairs an
`ErrorCode` with a message. The library has no exception type: a failure is an `Error` inside a
`Result`, and a broken precondition stops the process through `assert.hpp`.

`Detail::error_without_throwing()` builds an `Error`, or copies one, inside a `try`, and returns
the code with an empty message when the text cannot be allocated. A function that must not throw
builds its errors with it.

`InvalidArgument` is the code of a value a caller passed that breaks a rule the call states, such as
a label key `Runtime::create()` refuses. `StaleHandle` is the code of a global handle whose slot was
retired or reused since it was minted; `platform/memory` maps a failed resolve to it. New enumerators go at the end of `ErrorCode`. `tests/foundation/core/test_error.cpp` pins the number of each one.

## error_translation.hpp

### translate_exceptions

translate_exceptions() is the catch ladder of the library. It calls a function and returns a
`Result<void>`: nothing when the function returned, `AllocationFailed` for `std::bad_alloc`, and
for anything else the code the caller names, `KernelFailed` when it names none. The library
throws nothing itself, so what the ladder catches comes from SYCL, the standard library or the
caller's own callable. The ladder is written out in the function that owns the `try`, with no
rethrow, because a rethrow from a helper called inside a catch block crashes the process on the
Windows intel-llvm toolchain. Each `Error` is built by `Detail::error_without_throwing()` of
`error.hpp`, which returns the code with an empty message when the text cannot be allocated.

## export.hpp

### SUSHIRUNTIME_API, SR_API and SR_TYPE_API

On Windows, `SUSHIRUNTIME_API` expands to `__declspec(dllexport)` when `SUSHIRUNTIME_EXPORTS` is
defined and to `__declspec(dllimport)` otherwise. Elsewhere it expands to
`__attribute__((visibility("default")))`. `SR_API` is a short spelling of `SUSHIRUNTIME_API`.
`SR_TYPE_API` marks a type defined whole in a header that crosses the library boundary inside an
exception. It expands to the default visibility attribute outside Windows and to nothing on Windows.

## operation_id.hpp

### OperationID

An OperationID is the 32-bit FNV-1a hash of an operation's name, so a library names its operations
with strings and no registry hands out numbers. hash() reads each byte as unsigned: `char` is
signed on some platforms, and a name with a byte above 127 must hash to one value on every
machine of a cluster. The value 0, `K_NONE`, stands for "no operation", which is what a
default-constructed id holds and what is_named() tests.

### Literals

`Literals` is an inline namespace, so `"vec.add"_op` is found after `using namespace SushiRuntime;`
and after `using namespace SushiRuntime::Literals;`, which brings in the literal and nothing else.

## placement_class.hpp

### PlacementClass

A PlacementClass names the group a node belongs to by a dotted name such as `sushiai.replica`. It
holds `value`, the hash of the whole name, and `prefixes`, the hash of each prefix that ends right
before a dot, at most `K_MAX_PREFIX_DEPTH` (4) of them, so `sushiengine.matter.water` holds the
hashes of `sushiengine` and `sushiengine.matter`. It stores no name, so it is trivially copyable
and no plan depends on a string that must outlive it. The hash is OperationID::hash(), so the
library has one FNV-1a implementation. Equality compares `value` only. has_prefix() looks for a
hash among the prefixes and never matches the whole name, so a rule for `a.*` matches `a.b` and
not `a`. The value 0, `K_NONE`, stands for "no class", which a default-constructed class holds
and is_named() tests. The `_class` literal sits in the same inline `Literals` namespace as `_op`.

## ref_counted.hpp

### RefCounted

The counter starts at 0. Each sushi_ptr copy increments it with relaxed ordering; no synchronisation
is needed, because ownership cannot change without an existing reference. The last release() issues
an acquire fence before calling delete, so all prior writes are visible to any thread that had access
through an earlier reference.

## result.hpp

### Result

`Result<T, E>` holds a value of type `T` or an error of type `E` in a `std::variant`. `E` defaults
to `Error`, so `Result<T>` is the type a function of the library returns. `has_value()` and
`explicit operator bool` report which one is held. `make_error` wraps an error payload in
`ErrorWrapper`, and the `Result` constructor that takes an `ErrorWrapper` stores it as the error.

`Result<void, E>` is the form of a function that returns nothing on success. It is
default-constructed as a success, holds the error in a `std::optional`, and has `has_value()`,
`operator bool`, `value()` and `error()`.

### Accessors

`value()`, `operator*` and `operator->` return the success value, and `error()` returns the error.
`value()` and `operator*` on a `Result` that is about to be destroyed return the value as an
rvalue, so `auto plan = graph.compile().value();` moves the plan out. Calling an accessor on the
wrong side is a rule the caller broke, so it stops the process through `SR_VERIFY`. For a value
accessor on an `Error` the handler prints the stored message, so a program that calls `value()`
without a check stops with the reason on standard error. For another error type the handler prints
"the Result holds an error". `stored_error_text()` returns that line without
stopping: the stored message, the fixed line, or an empty text when a value is held.

## span.hpp

### One class in every language mode

SushiRuntime::span is one class under every language standard, so a function that takes a span has
the same signature in a C++17 and a C++20 translation unit. The class definition is the same text
in both, so a C++17 library and a C++20 consumer agree on it. From C++20 it also converts to and
from std::span, through two declarations outside the class: a trait that marks std::span as a view
an rvalue of which may be viewed, and std::ranges::enable_borrowed_range for SushiRuntime::span.
Both are keyed on \_\_cplusplus, not on the library macro \_\_cpp_lib_span, which is defined only
after a header such as \<span> has been included and so varies per translation unit.

## strong_id.hpp

### Why StrongID exists

StrongID is a strong typedef for integer identifiers. It stores one `Rep` and no other state.

A bare std::size_t parameter lets unrelated quantities be passed in each other's place, a device
index where an element count belongs for example, and the compiler stays silent. StrongID wraps an
integer in a distinct type keyed by a tag, so the compiler rejects the mix while the value still
occupies exactly one integer and the explicit constructor keeps construction intentional.

### StrongID

Two StrongID instantiations with different tags are unrelated types even when their underlying
representation matches, so one cannot be passed where the other is expected. The constructor is
explicit, so a raw integer never converts implicitly; the value is read through value(). A StrongID
is trivially copyable and has the size of `Rep`. It is not a trivial type, because its default
constructor sets the value to zero. It has `==`, `!=` and `<`, and its `std::hash` forwards to
`std::hash<Rep>`, so it can key a `std::map` or a `std::unordered_map`.

## version.hpp

### Headers and the loaded library

version.hpp gives the library's version in two forms. The macros hold the version of the headers
being compiled against. `runtime_version()` reports the version the loaded library was built from.
The two answers can differ, and a consumer that pins by tag needs both to catch that case. Without
that check, a stale shared library found first on the loader path fails late, and nothing points
back at the cause, when it could have failed at startup. `version_matches()` is that check.

`cmake/SushiRuntimeVersionCheck.cmake` compares the literals in version.hpp with the version in
`project()` when CMake configures the build, and stops the configure on a difference.

### runtime_version

`runtime_version()` is compiled into the library, not into the caller. It answers which binary the
program runs against, and not which headers the program compiled against.

### version_matches

`version_matches()` is the check a consumer makes once at startup. It returns true when the loaded
library is compatible with these headers. `version_matches(headers, loaded)` makes the same comparison over two versions the caller
gives, and the no-argument form passes it the header macros and `runtime_version()`. A mismatch means the headers and the binary came from
different releases. One source of a mismatch is an older shared library earlier on the loader path.
Without the check, the failure is a crash or a wrong answer at a later point, and nothing points
back at the cause.

It compares major and minor only. A patch release is defined not to change layout or behaviour, so
refusing to run against one would reject a compatible upgrade.

## Implementation

Sources of the `Core` layer that need a translation unit. The headers are in
`include/SushiRuntime/core/`.

### assert.cpp

Holds the process-wide `AssertionHandlerSlot`, the default handler and the slot members. `fail_assertion()` is compiled into the
library, so a failed check costs its caller one call and no formatting code.

### version.cpp

`runtime_version()` and `runtime_version_string()` read the same `SUSHIRUNTIME_VERSION_*`
macros a consumer sees in `version.hpp`, but the values are frozen when the library is
compiled. A consumer that compares its own macros with these two functions is comparing two
builds. They agree only when the binary it loaded is the one its headers describe.
