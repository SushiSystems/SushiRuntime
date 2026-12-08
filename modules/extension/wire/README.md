# wire

The module holds the bytes of the protocol: the little-endian field codec, the 12-byte frame header
and its version check, one struct per message with its encoder and decoder, and the router that
hands a frame to the handler of its type. It is an internal module: its headers reach the modules
that name it and the tests, and are never installed. It is built under `SR_ENABLE_DISTRIBUTED`, and
its names are in `SushiRuntime::Distributed::Wire`.

It depends on `core` and `transport`.

## Public entry points

| Header | Holds |
| --- | --- |
| `wire_codec.hpp` | `FieldWriter`, `FieldReader`, `CodecStatus`, `DecodeResult` |
| `wire_frame.hpp` | `FrameHeader`, the header's encoder and decoder, `check_protocol_version()` |
| `wire_messages.hpp` | one message struct per `MessageType` |
| `message_router.hpp` | `MessageRouter`, `RouteStatus` |

## Protocol versions

`K_PROTOCOL_VERSION` in `wire_frame.hpp` is 6. The header and the first three fields of `REJECT` and
`GOODBYE` are frozen for every version, so a peer of another version is answered with a `REJECT` of
reason `Version` that names both versions: this build's in `sender_version`, the peer's in its text.

| Version | What the code does with it | How it differs from version 6 |
| --- | --- | --- |
| 6 | reads and writes | the current version |
| 5 | rejects with `ProtocolMismatch` naming both versions | `TASK_DISPATCH` ends at the device index |
| 4 | rejects with `ProtocolMismatch` naming both versions | as 5, and a buffer id is one 64-bit word, the low word of the handle; a buffer handle is 20 bytes |
| 3 | rejects with `ProtocolMismatch` naming both versions | `HELLO` ends at the node name; `TASK_DISPATCH` ends at the output handles |
| 2 and 1 | rejects with `ProtocolMismatch` naming both versions | earlier layouts; see `modules/extension/distributed/README.md` |

## The parameters of TASK_DISPATCH

`TASK_DISPATCH` carries its parameters after the name: a count byte, then that many little-endian
64-bit words. `TaskDispatchMessage::parameters` is a `std::vector` of exactly the words sent. The cap
depends on what runs: a whole task carries at most `K_MAX_DISPATCH_PARAMETERS` (8), a node's own cap,
and a part carries at most `K_MAX_PART_DISPATCH_PARAMETERS` (32), the split's cap
`K_MAX_SPLIT_PARAMETERS`. Encode refuses more with `TooLong`. Decode refuses a count above 32 at the
count byte with `OutOfRange`, and once it has read the range it refuses, at the same offset, a whole
task with more than 8. The layout of version 6 is the same for both; only the bound differs.

## Device key and profile in HELLO, version 6

Each HELLO device carries its `DeviceKey` (22 bytes) and its static profile: capacity, reserve,
memory bandwidth, base throughput, a list of (kind, rate) pairs and an optional power. Every rate
is a finite f64 at least zero; any other value refuses the HELLO. An all-zero profile means the
worker reported none.

## The part range in version 6

`TASK_DISPATCH` ends with the part's range: `part_first` and `part_last`, two little-endian 64-bit
integers after the device index, so the payload is 16 bytes longer than in version 5. `[0, 0)` means
the task runs whole, through the operation's `KernelRegistry::Kernel`, as before. Any other range is
one part of a split node: the worker hands it to the operation's part kernel with that range, the
dispatch's parameters as the split's parameters, and the inputs then the outputs as byte operands.
After the range come the part's outputs: a 32-bit count, then per output its operand position (32-bit)
and the bytes the part writes of it as `ByteRuns` (start, run length, run stride, run count, four
64-bit integers), 36 bytes each. A whole task carries a count of 0. A part carries one entry per
output, in the order of the outputs, at distinct positions below the operand count; the inputs take
the positions no output names, in order. Decode refuses with `OutOfRange` an entry whose runs pass
the output's size, overlap, have a run of length 0, or number more than `K_MAX_PART_RUNS` (2^20);
`runs_fit()` holds that check. The worker writes the part's operands into those positions and sends
back only the bytes of the runs.

A worker with no part kernel for the operation answers `TASK_RESULT` with `UnknownOperation`, and a
range whose `part_first` is not below `part_last` with `KernelFailed`. A worker whose runtime has no
device queue answers a part with `PartUnsupported` (value 7), so the master can tell a worker that
cannot run parts from one that lacks a kernel.

## The buffer name since version 5

Every field that named a buffer in version 4 holds a `GlobalHandle` in version 5: the inputs and
outputs of `TASK_DISPATCH`, the outputs of `TASK_RESULT`, the handle of `BUFFER_CHUNK`, and the id
of `BUFFER_REQUEST`, `BUFFER_ABORT` and `BUFFER_RELEASE`. A handle is two little-endian 64-bit words,
`to_high_word()` first and `to_low_word()` second (16 bytes). A buffer handle is then the global
handle, a 32-bit version and a 64-bit size: 28 bytes. A decoder accepts the null handle, which is 16
zero bytes; the layer above refuses it where a buffer is required.

## Messages that gained fields in version 4 and keep them

| Message | Fields after the version 3 fields |
| --- | --- |
| `HELLO` | the operating system (1 byte: 0 unknown, 1 Linux, 2 Windows); the devices (a 32-bit count, then per device the kind in 1 byte, the name as a string, the memory in a 64-bit integer); the labels (a 32-bit count, then per label the key and the value, each a string) |
| `TASK_DISPATCH` | the index of the worker's device that runs the kernel (32-bit); the master sends 0 until placement fills it |

The device kind is 0 CPU, 1 GPU, 2 accelerator or 3 other. A string is a 16-bit length and its bytes,
at most 255. A decoder checks a device count against 11 bytes per device and a label count against 4
bytes per label before it reserves. A decoded `HELLO` holds views into the payload for the names, the
keys and the values, as it does for the build id and the node name.
