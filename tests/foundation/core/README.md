# core tests

The tests of the `core` module, mirroring `modules/foundation/core/`.
`tests/foundation/core/CMakeLists.txt` builds them into `sr_core_test_objects`, linked into `sr_foundation_tests`. `sr test` runs them with
the rest; `sr run sr_foundation_tests -- --gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## test_allocation.cpp

A `RecordingAllocationOwner` records each release and the address it was given; the addresses are never
dereferenced.

| Test | What it proves |
| --- | --- |
| `ReleasesOnceOnDestruction` | A destroyed allocation releases its address once, to its owner. |
| `MoveTransfersTheRelease` | A move hands the release to the target, so the address is released once. |
| `MoveEmptiesTheSource` | A moved-from allocation is empty and holds no bytes. |
| `MoveAssignmentReleasesTheOverwrittenAddressFirst` | Assigning over an allocation releases the address it held before it takes the new one. |
| `AnEmptyAllocationHasNoAddressAndNoBytes` | A default allocation is empty and holds 0 bytes. |
| `ResetOnANonNullAddressWithNoOwnerReleasesNothing` | `reset()` on an allocation with no owner empties it and releases nothing. |

## test_assert.cpp

The file covers `SR_ASSERT`, `SR_VERIFY`, `SR_FATAL`, `set_assertion_handler()` and `AssertionHandlerSlot`. It defines
`SR_ENABLE_ASSERTIONS` as 1 before the include, so `SR_ASSERT` is checked in a release build of
the tests too.

### Death tests

The suite is `Medium_AssertDeathTest`, since each death test starts a child process. Each of the three
stop tests runs its macro in a child process and matches the line the default
handler writes against the message or the condition's text, followed by `test_assert.cpp:` and
the line of the macro.

### `TheProcessWideHandlerIsCalledBeforeTheProcessStops`

The handler is installed inside the child process, so the parent keeps the default. The handler
returns, and the child still dies.

### `Small_AssertionHandlerSlot`

The slot tests run on a slot of their own and touch no process-wide handler. `AReportCallsTheHeldHandlerWithTheWholeFailureAndReturns`
reports a hand-built failure and reads its four fields back through a recording handler;
`ExchangeReturnsTheHandlerItReplaces` and `ExchangingNullRestoresTheDefaultHandler` state the exchange rule.

## test_delegate.cpp

The file covers `Delegate`: the empty state, invocation and return values, argument
forwarding, move semantics (a move leaves the source empty), destruction of the erased target, and
that a move-only target is held without a copy.

### `HoldsMoveOnlyTarget`

The lambda captures a `unique_ptr`, so it cannot be copied. After the `Delegate` is moved, the source is
empty and the destination returns the pointee.

### `DestroysTarget`

The lambda owns a copy of the `shared_ptr`. Destroying the `Delegate` must run the destructor of the
lambda and release that copy.

### `VoidSignatureDiscardsResultOfValueCallable`

A `Delegate<void(int)>` holds a lambda that returns an `int`. The call runs the lambda and drops
the value it returns.

## test_determinism.cpp

The file tests Determinism: the distinct enumerators, the zero default and the one-byte width.

| Test | What it proves |
| --- | --- |
| `EnumeratorsHoldDistinctValues` | The four enumerators hold four different values. |
| `UnstatedIsTheZeroValue` | Unstated is 0, and a value-initialised Determinism is Unstated. |
| `IsOneUnsignedByte` | The type is one byte and is backed by `std::uint8_t`. |

## test_error.cpp

The file covers `ErrorCode` and its `to_string`.

### `EveryEnumeratorKeepsItsNumber`

`ErrorCode` is stored as a `std::uint8_t` and crosses the library boundary inside `Error`. A consumer
built against an older header compares the numbers it compiled in, so a new enumerator goes at the
end and the test pins each number, `ProtocolMismatch` at 10, `InvalidArgument` at 11 and `StaleHandle` at 12.

## test_recording_allocation_owner.cpp

A `RecordingAllocationOwner` appends each address it is asked to release to a vector the test owns.
The addresses are never dereferenced.

| Test | What it proves |
| --- | --- |
| `KeepsEachReleaseInCallOrder` | The owner keeps each released address in call order, repeats included. |
| `AnAllocationReleasesItsAddressOnceThroughIt` | An `Allocation` holding the owner releases its address once, when it ends, and not before. |

## test_ref_counted.cpp

The file covers the intrusive reference count `RefCounted` and its smart pointer `sushi_ptr`: single
ownership, copy and move semantics, polymorphic deletion, and concurrent counting without
a race. `leak()` is tested with `sushi_ptr`. The three single-thread tests are `Small_`; the concurrent one
starts threads and is `Medium_`.

## test_result.cpp

The file covers the accessors of `Result`: `value()` and `operator*` on a const, a non-const and
an expiring `Result`, `operator->` on a const and a non-const one, and `error()` on both. It covers
`Result<void>` too. The text an accessor stops the process with is `stored_error_text()`, read in
`Small_Result` without a stop. An accessor used on the wrong side stops the process; that stop is a
process death, so those cases are death tests in the suite `Medium_ResultDeathTest`, medium by
nature because each starts a child process, which GoogleTest runs before the other suites.

### `K_ERROR_OF_VALUE`, `K_VALUE_OF_ERROR`, `lost_device`

`K_ERROR_OF_VALUE` is the pattern of the line `error()` makes the handler write on a value.
`K_VALUE_OF_ERROR` is the text a value accessor hands the handler when the error type is not
`Error`. `lost_device` returns `ErrorCode::DeviceLost` with the message "lost the device".

### `SuccessValueIsReadThroughEveryValueAccessor`

The test reads an `int` through `value()` and `operator*`, writes it through `value()`, and reads it again
through a const reference. It reads a `std::string` through `operator->` on a value and on a const
reference.

### `AnExpiringResultGivesItsValueAway`, `AValueAccessorOnAnExpiringErrorStops`

`value()` and `operator*` on a temporary `Result` of `std::unique_ptr<int>` move the pointer out,
which a copy could not do. On a temporary that holds `lost_device()` both stop the process with
the stored message.

### `ErrorOnErrorReturnsTheStoredError`

`error()` on a `Result` that holds an error returns the stored code and message, and a write
through the non-const form is read back through the const one.

### `EveryValueAccessorOnAnErrorStopsWithTheStoredMessage`

Each of the six value accessors on a `Result` that holds `lost_device()` stops the process, and
the line the handler writes holds "lost the device".

### `TheStopTextOf...`

`stored_error_text()` is the line the handler writes. For an `Error` it is the stored message; for
another error type, a `Result<void, int>` included, it is the fixed line of `K_VALUE_OF_ERROR`; for a
value or a void success it is empty. Six small tests state the rows.

### `ErrorOnAValueStops`

`error()` on a `Result` that holds a value, const or non-const, stops the process.

### `VoidSuccessHoldsNoError`, `VoidValueReturnsOnSuccess`, `VoidErrorReturnsTheStoredError`

A default-constructed `Result<void>` is a success, and `value()` returns. One built from
`make_error` reports no value and returns the stored error from both forms of `error()`.

### `VoidValueOnAnErrorStopsWithTheStoredMessage`, `VoidErrorOnSuccessStops`

`value()` on a failed `Result<void>` stops the process with the stored message. `error()` on a
success stops the process.

## test_span.cpp

The file covers `SushiRuntime::span`: construction, subviews and the container binding rules; a helper takes each container as a row. The binding
rules are static_asserts: a non-const span does not bind to an rvalue container, and a const span binds to
one. Under C++20 the file also checks conversion to and from `std::span`.

### `sum`

`sum` adds the elements of a span of const ints.

### `DefaultIsEmpty`

A default span is empty, has size 0 and a null data pointer.

### `ConstructsFromPointerAndCount`

A span built from a pointer and a count points at the first element and reports the count as its size
and the byte count as its `size_bytes`. Its element 1 reads 20.

### `ConstructsFromAnLvalueContiguousContainer`

A span built from a C array, a vector or a `std::array` has the container's data pointer and size. One helper
takes each container as a row.

### `AnLvalueVectorSpanWritesThrough`

A write through a span over an lvalue vector changes the vector's first element.

### `ConstViewAliasesAConstOrNonConstContainer`

A const span over a const vector, and over a non-const one, has the vector's size and data pointer.

### `AcceptsTemporaryContainerForConstElements`

A const span accepts a temporary vector, and `sum` over that vector returns 6.

### `FirstSelectsTheLeadingElements`, `LastSelectsTheTrailingElements`, `SubspanSelectsAWindow`

On a span of the four values 1 to 4, `first(2)` holds 1 and 2, `last(2)` holds 3 and 4, `subspan(1, 2)`
holds 2 and 3, and `subspan(1)` has size 3 and ends at 4.

### `ConvertsToAndFromStdSpan`

Compiled under C++20 only. A `std::span` over an array converts to a span and back. Both conversions keep
the data pointer and the size of 3.

## test_strong_id.cpp

The file covers `StrongID`. Its `static_assert`s state that an id is trivially copyable, has
the size of its representation and does not convert from an integer.

### `ExplicitConstructionKeepsValue`

An id built from an integer returns that integer from `value()`.

### `EqualityComparesValues`, `OrderingFollowsValues`

`==`, `!=` and `<` compare the wrapped integers, and an ordered map lists its keys in that order.

### `UsableAsUnorderedMapKey`, `HashForwardsToRepresentation`

An id is a key of `std::unordered_map`, and `std::hash` of an id equals `std::hash` of its integer.

## test_sushi_ptr.cpp

The file covers the construction, comparison and ownership rules of `sushi_ptr`. Three static_asserts check
that a raw pointer converts to `sushi_ptr` only explicitly, and that this construction does not throw.

### `Probe`

`Probe` is a `RefCounted` payload that holds a reference to an external counter. Its destructor increments
that counter.

### `DerivedProbe`

`DerivedProbe` is a `Probe` subclass. It compares a base-typed `sushi_ptr` with a derived one.

### `RawPointerComparisonKeepsCount`

The test compares an owner with its own raw pointer, const and non-const, and with another object's raw
pointer, in both orders. The owner's reference count is unchanged afterwards, and nothing is destroyed.

### `BaseTypeComparisonKeepsCount`

A base-typed `sushi_ptr` and a derived one compare equal in both orders. Neither reference count changes.

### `NullComparisonsAreUnambiguous`

An empty and a non-empty `sushi_ptr` compare with `nullptr` and with a null `const Probe*`, in both orders.
A non-empty `sushi_ptr` does not compare equal to a null raw pointer.

### `SelfAssignmentKeepsObject`

Copy-assigning a `sushi_ptr` to itself, and then move-assigning it to itself, keeps the object. Its count is
1 afterwards, and nothing is destroyed.

### `ResetReleasesTheOldObject`, `ResetTakesTheNewObject`

Resetting the first owner to the second owner's object destroys the object the first owner held. The second
object then has a count of 2, and resetting the first owner to null leaves it with a count of 1.

### `LeakRoundTripHandsReferenceBack`

`leak()` empties the owner and leaves the reference count of 1 on the raw pointer. Constructing a new
`sushi_ptr` from that pointer makes the count 2, and the count returns to 1 when the new owner is destroyed.
A `release()` on the raw pointer then destroys the object.

## test_version.cpp

The file covers `version_matches()`, `require_matching_version()` and the comparison behind them. The suite
`Small_VersionMatch` runs `version_matches(headers, loaded)` over rows: the patch may differ, the minor and the major may not.
The two tests that read the loaded library are `Medium_Version`.

### `TheTestProgramMatchesTheLibraryItLoaded`

The test program and the library it loads are built from one tree, so `require_matching_version()`
returns here. The mismatch cases call `Detail::require_same_release`, the function it forwards to,
with two versions the test chooses.

### `APatchDifferenceDoesNotStop`

Only the major and the minor are compared. A patch release changes no header a consumer compiled. The call
runs in a child process that exits with 0, so the test fails if the call stops it.

### `AnOlderLibraryStopsWithBothVersions`, `ANewerLibraryStopsAndIsCalledNewer`

A mismatch stops the process. The line the handler writes is compared, because it is what a person
reads when the loader picked up a stale `sushiruntime` library: both versions, and which of the
two is the older.

## test_bit.cpp

The file tests popcount_u64() and countr_zero_u64() on edge and mixed words.

| Test | What it proves |
| --- | --- |
| `PopcountCountsEverySetBit` | Checks the bit count of an empty, a full and a mixed word. |
| `CountrZeroFindsTheLowestSetBit` | Checks the trailing zero count, including 64 for a word with no bit set. |

## test_capture_fingerprint.cpp

| Test | What it proves |
| --- | --- |
| `EqualBytesOfOneTypeAreEqual` | Two captures of one type with equal bytes have equal fingerprints |
| `ADifferentCapturedValueDiffers` | A different captured value makes them differ |
| `EqualBytesOfTwoTypesDiffer` | Equal bytes of two types differ, since the kernels' code differs |
| `ACaptureThatIsNotTriviallyCopyableIsUnknown` | A part that is not trivially copyable leaves a fingerprint that equals nothing, itself included |
| `AnUnknownCaptureKeepsItsKernel` | A capture with unknown bytes still names its kernel, so `has_same_kernel()` matches one type and not another |
| `ACaptureOverTheLimitIsUnknown` | A capture over `K_MAX_CAPTURE_BYTES` is not fingerprinted |
| `ADifferentBoundPointerDiffers` | A different bound pointer makes two fingerprints of one capture differ |
| `PointersPastTheLimitMakeItUnknown` | Eight pointers fit and a ninth leaves the fingerprint unknown |
| `ADefaultFingerprintIsUnknown` | A fingerprint built empty knows neither bytes nor a kernel |

## test_cancel_signal.cpp

| Test | What it proves |
| --- | --- |
| `ANewSignalIsNotCancelled` | A new signal reports no cancellation. |
| `ACancelHoldsUntilCleared` | A cancel holds through repeated reads. |
| `ClearDropsTheCancel` | `clear()` drops a cancel. |

## test_clock.cpp

The file runs `ClockContract` (`tests/support/clock_contract.hpp`) on `ManualClock` and on `SteadyClock`,
and adds what each promises of its own.

| Test | What it proves |
| --- | --- |
| `ClockContract.ALaterReadingIsNeverSmaller` | No reading of either clock is smaller than the one before. |
| `Small_ManualClock.ReadsItsStartTime`, `AdvanceMovesTheReadingByTheStep` | A manual clock reads its start time and moves by the step a test gives it. |
| `Small_ManualClock.SteadyTimeMovesByTheStepOfTheClock` | Two `steady_time()` readings lie as far apart as the clock moved. |
| `Medium_SteadyClock.SteadyTimeLiesBetweenTwoReadingsOfTheMachine` | `steady_time()` of the machine's clock is what `std::chrono::steady_clock` reads. |

## test_common.cpp

The file tests the powers of two the alignment constants of common.hpp promise. The values themselves
are not tested.

| Test | What it proves |
| --- | --- |
| `AlignmentsArePowersOfTwo` | Both alignments are powers of two and the default covers a cache line. |

## test_error_translation.cpp

The file tests translate_exceptions(): success, a standard exception, bad_alloc and an unnamed
throw.

| Test | What it proves |
| --- | --- |
| `AReturningFunctionGivesAValue` | A function that returns gives a value and runs once. |
| `AStandardExceptionKeepsItsText` | A standard exception becomes the given code with its text. |
| `BadAllocIsAllocationFailed` | `bad_alloc` is AllocationFailed whatever code the caller gave. |
| `AnUnnamedThrowGetsTheFixedMessage` | A thrown non-exception is named, and the default code is KernelFailed. |

## test_executor.cpp

`ExecutorContract` (`tests/support/executor_contract.hpp`) runs small on `SeededExecutor`, drained by
`run_all()`, and medium on a `ThreadPoolExecutor` of two workers, drained by `wait_idle()`.

| Test | What it proves |
| --- | --- |
| `EveryPostedJobRunsOnce` | Three posted jobs each run once. |
| `AJobPostedByAJobRuns` | A job a running job posts runs before the drain returns. |
| `RunOneOnNothingPendingReturnsFalse` | `run_one()` on an executor holding no job runs nothing and returns false. |

## test_thread_pool_executor.cpp

| Test | What it proves |
| --- | --- |
| `APoolOfNoWorkersRunsAJobOnlyInsideRunOne` | A pool of no workers starts no thread; a posted job waits for `run_one()`. |
| `AJobRunsOnAWorkerThread` | A pool's worker runs a job nobody steps, on a thread other than the poster's. |

## test_seeded_executor.cpp

| Test | What it proves |
| --- | --- |
| `OneSeedReplaysOneOrder` | Two executors of one seed run sixteen posts in the same order. |
| `AJobPostedByAJobRunsInTheSameDrain` | `run_all()` counts a job a running job posted. |
| `RunOneLeavesTheOtherJobsPending` | `run_one()` runs one of two jobs and leaves the other pending. |

## test_export.cpp

The file tests the export macros: each one is defined, and SR_API spells SUSHIRUNTIME_API.

| Test | What it proves |
| --- | --- |
| `ShortSpellingExpandsLikeTheLongOne` | The short spelling expands to the same attribute as the long one. |
| `AConsumerLinksAndCallsAnExportedSymbol` | A consumer links an exported symbol of the library and calls it. |

## test_operation_id.cpp

The file tests OperationID: the FNV-1a hash, the literal, naming and ordering.

| Test | What it proves |
| --- | --- |
| `HashIsFNV1a` | Checks the hash against the FNV-1a offset basis and a published value. |
| `LiteralMatchesTheExplicitHash` | The literal hashes at compile time and equals the explicit form. |
| `DefaultIsUnnamed` | The default names nothing. |
| `OrderFollowsTheValue` | Ordering follows the value. |

## test_placement_class.cpp

The file tests PlacementClass: the whole-name hash, the prefix hashes, the literal and naming.

| Test | What it proves |
| --- | --- |
| `ValueIsTheHashOfTheWholeName` | The value equals OperationID::hash() of the name. |
| `ThreeSegmentNameHoldsTwoPrefixes` | A three-segment name holds the hashes of its two prefixes. |
| `OneSegmentNameHoldsNoPrefix` | A one-segment name holds none. |
| `SixSegmentNameKeepsFourPrefixes` | Prefixes past `K_MAX_PREFIX_DEPTH` are not kept. |
| `HasPrefixMatchesStrictPrefixesOnly` | has_prefix() finds a prefix and never the whole name. |
| `DefaultIsUnnamed` | The default names nothing. |
| `EqualityComparesTheValue` | Equality compares the value. |

## test_node_cost.cpp

NodeCost and NodeDType, the work a caller states one dispatch of a node does.

| Test | What it proves |
| --- | --- |
| `Small_NodeCost.NamesItsDtype` | Each element type has its name and that an unstated one has none. |
| `Small_NodeCost.ADefaultCostStatesNoDtype` | A default cost states no element type, the generic kind and zeros. |
| `Small_NodeCost.HoldsReadAndWrittenBytesApart` | Read and written bytes are held apart and moved bytes is their sum. |
| `Small_NodeCost.IsATriviallyCopyableValue` | A cost is a trivially copyable value. |
| `Small_NodeCost.EqualityComparesEveryField` | Equality compares every field, the kind and the dtype included. |

## test_operation_kind.cpp

OperationKind, the consumer-named class of work a node's operations belong to.

| Test | What it proves |
| --- | --- |
| `Small_OperationKind.ADefaultKindIsGeneric` | A default kind is the generic kind. |
| `Small_OperationKind.AKindIsTheHashOfItsName` | A kind is the FNV-1a hash of its name, the literal included. |
| `Small_OperationKind.DistinctNamesGiveDistinctKinds` | Distinct names give distinct kinds, and kinds order by their hash. |
| `Small_OperationKind.IsAFourByteValue` | A kind is a four-byte trivially copyable value. |

## test_work_sharing.cpp

`Small_WorkSharing.IsOneByteWithOffAsZero`: `WorkSharing` has `std::uint8_t` as its underlying type,
as SushiBLAS codes against it, and `Off` is 0.
