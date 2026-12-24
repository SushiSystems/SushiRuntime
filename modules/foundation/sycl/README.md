# sycl

The module holds what every SYCL user of the tree shares. `sycl_compat.hpp` hides the
differences between SYCL toolchains, so the rest of the tree is written once for intel-llvm,
oneAPI and AdaptiveCpp. `error_translation.hpp` turns what SYCL code throws into an `Error`,
`host_join.hpp` orders work of one SYCL context after events of another, and `event_wait.hpp` waits
for an event.
The module is internal: its headers are for the other modules of the library and are not installed.

It depends on the SYCL headers of the toolchain and on `core`, for `Error` and `Result`.

## Public entry points

`sycl_compat.hpp` declares the helpers that submit a host task the same way on every
toolchain. A module that needs a toolchain-specific spelling adds it here, not at its call
site.

`error_translation.hpp` defines `Internal::SYCL::translate_exceptions()`. Every catch ladder
around SYCL code in the engine and the surface sources is a call of it.

`event_wait.hpp` defines `Internal::SYCL::wait()` and `Internal::SYCL::wait_and_throw()`. A thread
that may wait for an event of a CPU device while another thread waits too goes through them and never
calls the event's own wait.

`host_join.hpp` defines `Internal::SYCL::submit_host_join()`. Every submission of the library that must
wait for an event of another context waits for the event of a join instead.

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

## event_wait.hpp

### wait and wait_and_throw

Both ask the event for its status and yield the processor until the work behind it has ended or
failed. They then call the event's own `wait()` or `wait_and_throw()`, which returns at once, makes
the bytes visible to the host and throws what the work threw.

The thread stays out of the device runtime because Intel's OpenCL CPU runtime can block it for good.
A thread inside `clWaitForEvents` joins the device's thread pool and runs commands there, those of
other queues included. Eight threads that shared two queues of one context, each waiting for its own
copies of USM, blocked each other in 5 of 5 runs on four hardware threads. Kernels in place of copies
blocked in 4 of 4 runs there and in 2 of 5 runs on twelve. One queue, or a context for each queue, did
not block in three runs each (intel-llvm clang 21, Windows, 2026-12-24). SYCL gives the queues of two
runtimes of one process one default context, so an in-process cluster on a CPU device meets the case;
its nightly benchmark stopped there on a runner of four processors.

The chain layer waits for a whole in-order queue that no other thread uses. 12 runs of up to eight
such threads did not block, so it calls `sycl::queue::wait_and_throw()`.

The loop never asks an event for its backend. On intel-llvm `event::get_backend()` ends in an access
violation for a host task that is still pending, since a host task belongs to no context.

An AdaptiveCpp event may advance only while a thread waits for it, so on that toolchain both
functions are the event's own call.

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
