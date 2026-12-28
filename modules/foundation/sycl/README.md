# sycl

The module holds what every SYCL user of the tree shares. `sycl_compat.hpp` hides the
differences between SYCL toolchains, so the rest of the tree is written once for intel-llvm,
oneAPI, AdaptiveCpp and SushiSYCL. `backend_name.hpp` does the same for the names of the backends,
`external_memory_extension.hpp` for the import of memory from another API, and
`peer_access_extension.hpp` for access to the memory of a peer device, and `kernel_id_extension.hpp`
for the kernels a program holds. `toolchain_version.hpp` names
the toolchain and its version. `error_translation.hpp` turns what SYCL code throws into an `Error`, `host_join.hpp` orders work of one SYCL context after
events of another, and `event_wait.hpp` waits for an event.
The module is internal: its headers are for the other modules of the library and are not installed.

It depends on the SYCL headers of the toolchain and on `core`, for `Error` and `Result`.

## Public entry points

`sycl_compat.hpp` declares the helpers that submit a host task the same way on every toolchain, and
the one that says where SYCL reports only host USM. A module that needs a toolchain-specific
spelling adds it here, not at its call site.

`backend_name.hpp` defines a constant for each backend, `Internal::SYCL::K_CUDA_BACKEND` for one, and
`Internal::SYCL::backend_name()`. No other file spells a backend for a toolchain.

`external_memory_extension.hpp` defines `SR_HAS_EXTERNAL_MEMORY` and, where it is 1, the namespace
`Internal::SYCL::ExternalMemoryExtension`. Code that imports external memory checks the macro and names
the extension through the namespace.

`peer_access_extension.hpp` defines `SR_HAS_PEER_ACCESS`, which code that asks a device for its peers
checks.

`kernel_id_extension.hpp` defines `SR_HAS_KERNEL_IDS`, 1 on DPC++ and SushiSYCL. AdaptiveCpp has no
`sycl::get_kernel_ids()`, so code that asks which kernels fit a device checks it.

`toolchain_version.hpp` defines `Internal::SYCL::toolchain_version()`, the only code that reads a
version out of the macros of a toolchain. `full_text()` makes the text `SushiRuntime::sycl_toolchain()` returns, and
`recorded_text()` the one a profile records.

`error_translation.hpp` defines `Internal::SYCL::translate_exceptions()`. Every catch ladder
around SYCL code in the engine and the surface sources is a call of it.

`event_wait.hpp` defines `Internal::SYCL::wait()` and `Internal::SYCL::wait_and_throw()`. A thread
that may wait for an event of a CPU device while another thread waits too goes through them and never
calls the event's own wait.

`host_join.hpp` defines `Internal::SYCL::submit_host_join()`. Every submission of the library that must
wait for an event of another context waits for the event of a join instead.

`queue_marker.hpp` defines `Internal::SYCL::submit_queue_marker()`. A caller that has submitted many
steps to an in-order queue asks the marker's event whether all of them ended, with no wait.

The module has no sources. Its tests in `tests/foundation/sycl/` run the helpers on the toolchain the
build selected.

## sycl_compat.hpp

### has_host_task

has_host_task uses SFINAE to test at compile time whether a command group handler has the standard
host_task method.

### enqueue_host_task

enqueue_host_task() picks the host execution mechanism the toolchain has. A handler with host_task
uses it. AdaptiveCpp has none, so the callable goes through AdaptiveCpp_enqueue_custom_operation;
the custom operation runs on the host once its dependencies are satisfied. Its interop_handle
argument is unused, and the lambda accepts it generically so that its type need not be named. The
callable takes no arguments.

### reports_only_host_usm

AdaptiveCpp's CPU backend reports shared and device USM as host USM, so on that device the answer of
`get_pointer_type()` does not tell the kinds apart. The other toolchains report the kind that was
allocated.

## backend_name.hpp

AdaptiveCpp names its backends `ocl`, `level_zero`, `cuda` and `hip`; DPC++ and SushiSYCL write
`opencl` and, for the others, names such as `ext_oneapi_cuda`. The constants hide the two spellings. A
backend outside the four, such as the CPU backends of AdaptiveCpp and SushiSYCL, is named `other`.
`is_host_backend()` tells those two from the rest: they run kernels on the CPU with no driver below
them. DPC++ reaches the CPU through OpenCL and has no such backend.

## external_memory_extension.hpp

The import of a handle from Vulkan is part of DPC++'s bindless-images extension, which
`SYCL_EXT_ONEAPI_BINDLESS_IMAGES` announces. SushiSYCL offers the same functions in the same header and
has no images, so it leaves that macro undefined and announces the functions with
`SUSHISYCL_EXT_EXTERNAL_MEMORY`. AdaptiveCpp has neither. The header turns the two into one answer.

## peer_access_extension.hpp

`SYCL_EXT_ONEAPI_PEER_ACCESS` announces the functions in SushiSYCL and in DPC++ from clang 23 on. The
DPC++ of clang 21 has them and leaves the macro undefined, so the header counts every DPC++.
AdaptiveCpp has none.

## event_wait.hpp

### wait and wait_and_throw

Both ask the event for its status and yield the processor until the work behind it has ended or
failed. They then call the event's own `wait()` or `wait_and_throw()`, which returns at once, makes
the bytes visible to the host and throws what the work threw.

The thread stays out of the device runtime because Intel's OpenCL CPU runtime can block it for good.
A thread inside `clWaitForEvents` joins the device's thread pool and runs commands there, those of
other queues included. The table counts runs whose threads each submit thousands of kernels of a few
microseconds and wait for every one (intel-llvm clang 21, Windows, 2026-12-24). A run that had not
ended after 12 to 20 s counts as blocked; the others took under 2 s.

| Threads that wait at once | Blocked on four processors | Blocked on twelve |
| --- | --- | --- |
| Two or eight in `sycl::event::wait()`, two queues of one context | 7 of 7 | 2 of 5 |
| Two or eight in `sycl::event::wait()`, one queue | 0 of 14 | 0 of 6 |
| Two or four in `sycl::queue::wait_and_throw()`, an in-order queue each | 0 of 45 | 0 of 15 |
| One in each of the two calls, two queues of one context | 11 of 15 | 1 of 10 |
| One in each of the two calls, a context for each queue | 4 of 12 | 2 of 8 |
| Two in this module's `wait()`, one in `sycl::event::wait()` | 0 of 6 | not run |

The two runtimes of an in-process cluster waited in `sycl::event::wait()` on a queue each; its nightly
benchmark stopped there on a runner of four processors.

The chain layer waits for its in-order queue with `sycl::queue::wait_and_throw()`, so chain runs do
not block each other. A chain run on a CPU device can still stop beside a thread of the program that
is in `sycl::event::wait()`, and beside a SYCL host task that depends on an event of that device.
[The integration guide](../../../docs/guides/INTEGRATION.md#7-troubleshooting) says what a program
calls in its place.

The device counts the thread that waits inside as one of its own, and runs on one thread fewer while
the library waits. `Benchmark_EventWait.AKernelUnderEachWait` measured kernels of 0.1, 1 and 10 ms at
1.07, 1.09 and 1.03 times their time under the event's own wait on twelve processors. On four, where
they take 0.25, 2.4 and 25 ms, the ratios were 1.32, 1.37 and 1.31 (medians of 7 and of 5 runs of 15
samples).

The loop never asks an event for its backend. On intel-llvm `event::get_backend()` ends in an access
violation for a host task that is still pending, since a host task belongs to no context.

An AdaptiveCpp event may advance only while a thread waits for it, so on that toolchain both
functions are the event's own call. `K_ADVANCES_UNWAITED` states it for code that would poll an
event: false on AdaptiveCpp, true elsewhere.

## host_join.hpp

### submit_host_join

submit_host_join() submits a host task that depends on the events it is given and does nothing. The
events may belong to any context, and work of any context may depend on the event it returns, because a
host task belongs to none.

Work that depends directly on an event of another context is legal in SYCL 2020 and unsafe on DPC++.
The DPC++ scheduler then builds a host task of its own between the two commands
(`sycl/source/detail/scheduler/graph_builder.cpp` of intel/llvm, read at commit `d5f649b7`). It enters
each command in the user list of the one before it and records no dependency beside that entry. The
cleanup of a command reads its dependencies to find the lists it has to leave, so a command deleted
before the one it depended on stays in that one's list, and the later cleanup of that one reads freed
memory. The process ends with `0xC0000005`; when the caller catches the violation, the scheduler's
write lock stays taken and the next submission that needs it never returns. A host task the caller
submits enters neither list.

## queue_marker.hpp

### submit_queue_marker

submit_queue_marker() submits a command that does no work to an in-order queue and returns its event.
Where SYCL_EXT_ONEAPI_ENQUEUE_BARRIER is defined, on DPC++ and SushiSYCL, the command is
`ext_oneapi_submit_barrier()`. Elsewhere it is submit_host_join() of no event, which the queue itself
puts after the work before it.

A step submitted without an event leaves nothing to ask for its end, and a queue has no query for it
in SYCL 2020. The marker costs one command for any number of steps.

## error_translation.hpp

### error_code_of

error_code_of() returns the code of a `sycl::exception`. A failure whose `sycl::errc` is
`memory_allocation` is `AllocationFailed`, the code `std::bad_alloc` has, so refused memory
reads the same from the host and from a device. Any other failure takes the code the caller
passes, because the same `sycl::errc::runtime` means a lost device while a queue is built and a
failed kernel while a graph runs.

### translate_exceptions

translate_exceptions() calls a callable and returns what it throws as a `Result<void>`. It adds
the `sycl::exception` arm to `Detail::translate_exceptions()` of
`<SushiRuntime/core/error_translation.hpp>`, which holds the arms of the standard library and
does not include SYCL. The callable runs inside the function's own `try` and nothing is
rethrown: a rethrow from a helper crashes on the Windows intel-llvm toolchain.

| Call | `sycl::exception` | `std::bad_alloc` | other `std::exception`, other object |
| --- | --- | --- | --- |
| `translate_exceptions(function)` | `KernelFailed` | `AllocationFailed` | `KernelFailed` |
| `translate_exceptions(device_code, code, function)` | `device_code` | `AllocationFailed` | `code` |

In both rows a `sycl::exception` of `memory_allocation` is `AllocationFailed`.
