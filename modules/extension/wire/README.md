# wire

The module holds the bytes of the protocol: the little-endian field codec, the 12-byte frame header
and its version check, one struct per message with its encoder and decoder, and the routers that
hand a frame to the handler of its type. It is an internal module: its headers reach the modules
that name it and the tests, and are never installed. It is built under `SR_ENABLE_DISTRIBUTED`, and
its names are in `SushiRuntime::Distributed::Wire`.

It depends on `core`, `handle`, `machine` and `transport`.

## Public entry points

| Header | Holds |
| --- | --- |
| `wire_codec.hpp` | `FieldWriter`, `FieldReader`, `CodecStatus`, `DecodeResult` |
| `wire_frame.hpp` | `FrameHeader`, the header's encoder and decoder, `append_frame()`, `describe_refused_header()`, `check_protocol_version()` |
| `handshake_messages.hpp` | `HelloMessage`, `ChallengeMessage`, `ProofMessage`, each of one length |
| `worker_registration.hpp` | `WorkerRegistration`, which is the `REGISTER` message, and `unsendable_fact()` |
| `worker_device_profile.hpp` | `WorkerDeviceProfile`, `WorkerThroughput` |
| `wire_messages.hpp` | one struct for each of the other messages |
| `message_router.hpp` | `MessageRouter`, `RouteStatus` |
| `frame_router.hpp` | `FrameRouter`, `MalformedFrame` |
| `departure_words.hpp` | `loss_cause_words()`, `refusal_cause_words()`, `reject_reason_words()`, `goodbye_reason_words()`, `goodbye_words()` |

## frame_router.hpp

`FrameRouter` decodes a frame and calls the one handler of its message, so a handler takes the decoded
struct and a new message is one more `on<Message>()`. A payload that does not decode reaches no handler:
it goes to the refusal the router was built with, as a `MalformedFrame` with the type, the length and
where decoding stopped. The master and the worker each fill one router when they are built.

## handshake_messages.hpp

`HELLO` is the worker's public key (32 bytes), `CHALLENGE` the master's public key and its proof (64
bytes) and `PROOF` the worker's proof (32 bytes). Each struct names its one length as
`K_PAYLOAD_BYTES`, so the handshake refuses a header with any other length before it reads the payload.

## worker_registration.hpp

`WorkerRegistration` holds what a worker says of itself: its build, its facts, the profile of each
device, its operations, how many tasks it takes at a time and its cache budget. It is the `REGISTER`
message, and both sides keep this one type. A decoded registration owns its texts, so it outlives the
frame. `unsendable_fact()` names a text no `REGISTER` can carry, one above 255 bytes, so an agent
refuses to start with it.

The payload holds, in this order:

| Field | Bytes |
| --- | --- |
| build id, worker name | a string each |
| operating system | 1: 0 unknown, 1 Linux, 2 Windows |
| devices | a 32-bit count, then the devices |
| labels | a 32-bit count, then per label the key and the value, a string each |
| operations | a 32-bit count, then 4 for each operation id |
| `max_jobs` | 4 |
| cache budget | 8 |

A device is its kind in 1 byte (0 CPU, 1 GPU, 2 accelerator, 3 other), its name as a string, its memory
in 8 bytes, its `DeviceKey` in 22 and its static profile. The profile is the capacity and the reserve
(8 bytes each), the memory bandwidth and the base throughput (an f64 each), a 32-bit count of (kind,
rate) pairs of 12 bytes, and a bool with the power behind it when it is set. Every rate is finite and at
least zero; another value refuses the message. A profile of zeros means the worker reported none.

A string is a 16-bit length and its bytes, at most 255. A decoder compares each count with the bytes
that remain before it reserves.

## Protocol versions

`K_PROTOCOL_VERSION` in `wire_frame.hpp` is 7. The header and the first three fields of `REJECT` and
`GOODBYE` are frozen for every version, so a peer of another version is answered with a `REJECT` of
reason `Version` that names both versions: this build's in `sender_version`, the peer's in its text.
`REJECT` has two more reasons, `Authentication` and `Malformed`, that no version 7 peer sends: a wrong
proof and bytes that are no frame get no answer.

| Version | What the code does with it | How it differs from version 7 |
| --- | --- | --- |
| 7 | reads and writes | the current version |
| 6 | rejects with `ProtocolMismatch` naming both versions | `HELLO` and `PROOF` carry the worker's facts, there is no `REGISTER`, and no frame is sealed |
| 5 | rejects with `ProtocolMismatch` naming both versions | as 6, and `TASK_DISPATCH` ends at the device index |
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
task with more than 8. The layout is the same for both; only the bound differs.

## The part range of TASK_DISPATCH

`TASK_DISPATCH` ends with the part's range: `part_first` and `part_last`, two little-endian 64-bit
integers after the index of the worker's device that runs the kernel (32-bit). `[0, 0)` means
the task runs whole, through the operation's `KernelRegistry::Kernel`. Any other range is one part
of a split node: the worker hands it to the operation's part kernel with that range, the dispatch's
parameters as the split's parameters, and the operands as bytes. After the range come the part's
outputs: a 32-bit count, then per output its operand position (32-bit) and the bytes the part writes
of it as `ByteRuns` (start, run length, run stride, run count, four 64-bit integers), 36 bytes each.
A whole task carries a count of 0. A part carries one entry per output, in the order of the outputs,
at distinct positions below the number of inputs and outputs; the inputs take the positions no
output names, in order. Decode refuses with `OutOfRange` an entry whose runs pass the output's size,
overlap, have a run of length 0, or number more than `K_MAX_PART_RUNS` (2^20); `runs_fit()` holds
that check. The worker puts the part's operands into those positions and sends back only the bytes
of the runs.

An operand that a part updates, such as the `C` of a `gemm` with `beta` other than 0, is named twice:
as an output, and among the inputs, after all others, so that the worker pulls the bytes it holds
before the part. That input stands past the positions of the split's own operands. A split over
operands 0 and 1 that reads operand 0 and updates operand 1 is sent with two inputs, operand 0 and
operand 1, and one output at position 1; its kernel gets three operands and looks at the first two.

A worker with no part kernel for the operation, or whose runtime has no device queue, answers a part
with `PartUnsupported` (value 7), and the master sends it no more parts. A range whose `part_first` is
not below `part_last` ends as `KernelFailed`.

## The name of a buffer

Every field that names a buffer holds a `GlobalHandle`: the inputs and outputs of `TASK_DISPATCH`,
the outputs of `TASK_RESULT`, the handle of `BUFFER_CHUNK`, and the id of `BUFFER_REQUEST`,
`BUFFER_ABORT` and `BUFFER_RELEASE`. A handle is two little-endian 64-bit words,
`to_high_word()` first and `to_low_word()` second (16 bytes). A buffer handle is then the global
handle, a 32-bit version and a 64-bit size: 28 bytes. A decoder accepts the null handle, which is 16
zero bytes; the layer above refuses it where a buffer is required.
