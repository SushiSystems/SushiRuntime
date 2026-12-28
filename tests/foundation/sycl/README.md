# sycl tests

The tests of the `sycl` module, mirroring `modules/foundation/sycl/`.
`tests/foundation/sycl/CMakeLists.txt` builds them into `sr_sycl_test_objects`, linked into `sr_foundation_tests`. `sr test` runs them with
the rest; `sr run sr_foundation_tests -- --gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## benchmark_event_wait.cpp

`sr bench` runs it as `sr_sycl_benchmarks`, on a CPU device; it skips where SYCL reports none. Each case
takes 3 untimed and 15 timed samples and prints `SR_MEASUREMENT` lines in microseconds. `size` is the
number of steps each of the 12,288 work-items takes.

| Benchmark | What it measures |
| --- | --- |
| `Benchmark_EventWait.AKernelUnderEachWait` | A kernel from its submission until the event's own `wait()` returns, and until the library's returns, for 1,000, 10,000 and 100,000 steps. The two waits take turns. |
| `Benchmark_EventWait.SharedKernelsByWaitingThreads` | Twelve kernels of 100,000 steps that 1, 4 and 12 threads submit in equal shares and wait for at once. |

## compile_external_memory_extension.cpp

The file compiles the header alone and holds at compile time that DPC++ and SushiSYCL import external
memory, so a renamed macro of either stops the build and no test skips in silence.

## compile_kernel_id_extension.cpp

The file compiles the header alone and holds at compile time that DPC++ and SushiSYCL name the
kernels of a program.

## compile_peer_access_extension.cpp

The file compiles the header alone and holds at compile time that DPC++ and SushiSYCL grant peer
access.

## test_backend_name.cpp

The file tests the text name of a backend, which the log, the profile and the recorded facts state,
and which backend runs kernels on the CPU with no driver.

| Test | What it proves |
| --- | --- |
| `AKnownBackendHasItsName` | OpenCL, Level Zero, CUDA and HIP have their names on every toolchain. |
| `AnUnknownBackendIsOther` | A backend the library does not know is named `other`. |
| `ABackendOfADriverIsNotTheHostBackend` | OpenCL, Level Zero, CUDA and HIP do not count as the host backend. |

## test_error_translation.cpp

The file tests the SYCL error translation: device codes, allocation failures and other throws.

| Test | What it proves |
| --- | --- |
| `ASYCLExceptionTakesTheDeviceCode` | A SYCL exception takes the device code with its text. |
| `AMemoryAllocationErrorIsAllocationFailed` | A SYCL memory allocation failure is AllocationFailed. |
| `AStandardExceptionTakesTheOtherCode` | A standard exception takes the other code. |
| `AReturningCallGivesAValue` | A call that returns gives a value. |

## test_event_wait.cpp

The file tests the waits of `event_wait.hpp` on a CPU device and skips where SYCL reports none.

| Test | What it proves |
| --- | --- |
| `Medium_EventWaitOnACPUDevice.WaitReturnsOnceTheWorkEnded` | `wait()` returns after a copy, which has written its bytes. |
| `Medium_EventWaitOnACPUDevice.WaitReturnsOnceEveryEventEnded` | `wait()` of a list returns after the copies of two queues. |
| `Medium_EventWaitOnACPUDevice.WaitReturnsOnAnEventOfNoWork` | A default event ends the wait at once. |
| `Medium_EventWaitOnACPUDevice.RegressionThreadsThatWaitAtOnceAllReturn` | Eight threads that share two queues of one context and wait for 2,000 copies each all return. With `sycl::event::wait()` in its place the case hung in 5 of 5 runs on four hardware threads. |
| `Medium_EventWaitOnACPUDevice.WaitAndThrowRaisesTheErrorOfAPendingHostTask` | `wait_and_throw()` on a pending host task returns after it and raises what it threw. Every toolchain but AdaptiveCpp. |

## test_host_join.cpp

The file tests submit_host_join() on two queues of the program's device, each in a SYCL context of its own.

| Test | What it proves |
| --- | --- |
| `Medium_HostJoin.ACopyOfAnotherContextRunsAfterTheJoinedEvent` | A copy that waits for the join reads what a held copy of the other context writes. |
| `Medium_HostJoin.AJoinOfNoEventEnds` | A join given no event completes. |

## test_queue_marker.cpp

The file tests submit_queue_marker() on an in-order queue of the program's device.

| Test | What it proves |
| --- | --- |
| `Medium_QueueMarker.TheMarkerEndsAfterTheWorkBeforeIt` | The marker's event is pending while a host task submitted before it waits for the test, and the task has written its flag once the event ends. |
| `Medium_QueueMarker.TheMarkerOfAnEmptyQueueEnds` | A marker submitted to a queue with no work completes. |

## test_sycl_compat.cpp

The file tests the host task trait, enqueue_host_task() and reports_only_host_usm() on the program's queue, which the fixture base
of `tests/support/runtime_environment.hpp` hands out.

| Test | What it proves |
| --- | --- |
| `Small_SYCLCompat.TheTraitSeesAHostTaskMemberAndNoOther` | The trait is true for a handler type with a `host_task` member and false for one without. |
| `Medium_SYCLCompat.AHostTaskRunsOnce` | A host task enqueued through the shim runs once before wait() returns. |
| `Medium_SYCLCompat.TheHostUSMAnswerHoldsForTheDevice` | `reports_only_host_usm()` is true exactly where SYCL reports a shared allocation as host USM. |

## test_toolchain_version.cpp

The file tests what the toolchain of the build states and the two texts made from it. The rows of the
texts hold values of their own, so each toolchain's text is tested on every toolchain.

| Test | What it proves |
| --- | --- |
| `Small_ToolchainVersion.TheToolchainOfTheBuildIsNamed` | The toolchain this tree is built with states a version and is not `unknown`. |
| `Small_ToolchainVersion.TheFullTextHoldsAllThatIsStated` | The name, the version and the date of the compiler are in the text, and a part a toolchain does not state leaves no gap. |
| `Small_ToolchainVersion.TheRecordedTextIsTheDateWhereThereIsOne` | A DPC++ build records the bare date, as the records of earlier releases do, so `compare_records` still takes the two together. |
