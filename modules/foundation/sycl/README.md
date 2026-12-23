# sycl

The module holds what every SYCL user of the tree shares. `sycl_compat.hpp` hides the
differences between SYCL toolchains, so the rest of the tree is written once for intel-llvm,
oneAPI and AdaptiveCpp. `error_translation.hpp` turns what SYCL code throws into an `Error`, and
`host_join.hpp` orders work of one SYCL context after events of another.
The module is internal: its headers are for the other modules of the library and are not installed.

It depends on the SYCL headers of the toolchain and on `core`, for `Error` and `Result`.

## Public entry points

`sycl_compat.hpp` declares the helpers that submit a host task the same way on every
toolchain. A module that needs a toolchain-specific spelling adds it here, not at its call
site.

`error_translation.hpp` defines `Internal::SYCL::translate_exceptions()`. Every catch ladder
around SYCL code in the engine and the surface sources is a call of it.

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
