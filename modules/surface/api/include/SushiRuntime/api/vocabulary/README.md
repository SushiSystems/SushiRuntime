# api/vocabulary

The data-flow vocabulary of the fluent API: Reads and Writes, the capture wrappers, Coupled, On,
Dynamic and LateCount.

The sections below record why the code is the way it is. Each one is named after a header and the
symbol or passage it explains, and that header's file block cites this page.

## captures.hpp

### In

In wraps a Buffer so add() can both register the read and hand the kernel the raw element pointer.
The caller writes the data flow once and gets pointer capture and dependency ordering together. Out
and InOut are the same wrapper for the other two access intents.

## coupled.hpp

### Coupled

Coupled(out, in0, ...) names the States of one update rule: the first is written, the others are
read. add_coupled(Coupled(out, in0), kernel) hands the kernel the current and next field of `out`, then the
current field of each State read, in argument order. Every read sees the previous step's data,
because a State advances only after all of a step's kernels have run.

Each State read arrives as a `const A*`, and a kernel that declares the parameter `A*` does not
compile. The node registers those fields as reads, so two rules that read one State run
unordered; a kernel that could write through the pointer would race with the other.

Two States side by side in an argument list would say nothing about which one is written and
would leave no place for a launch. Coupled is one access descriptor, like Reads with Writes or a list of captures, so it sits after the launch the way they
do: add_coupled(Extent, Coupled(u, v), kernel) runs a coupled rule over a sub-box.

Coupled holds references and no copies. A rule over one State is add_rule(state, kernel), so a Coupled with
nothing to read does not compile.

## placement.hpp

### On

A kernel added with add_untracked() names no region, so the runtime cannot read its device from
its data. On states it. On(buffer) and On(state) take the device of the handle and keep its
liveness observer, so a graph whose handle was destroyed is refused with `DanglingResource`
like any other. A planned or empty handle states no device, so On(buffer) and On(state) built from it
carry a refusal: the recorder keeps an `InvalidArgument` error, as it does for a scope whose
rules fail, and records no node. On(DeviceIndex) or On(scope) places that kernel. On(DeviceIndex) names the device outright and watches nothing. On(scope) takes
the device a `PlacementScope` resolves to when the kernel is recorded, through the placement
rules in force; a scope whose rule fails leaves a refusal on the recorder and records no node
(`api/runtime/README.md`).

Without an On the kernel runs on DeviceIndex{0}, the default device of Runtime::buffer() and
Runtime::state(). A default buffer and a default untracked kernel therefore meet on one device.
The runtime does not rotate untracked kernels over devices: on a machine with two devices a
rotation would reach one that does not own the pointers the kernel captured.

On orders nothing. A kernel that must run before or after another names its data with Reads and
Writes and is added with add().

## dependencies.hpp

### read_key_of and write_key_of

read_key_of() and write_key_of() pull the read or write dependency region out of either data handle.
A Buffer maps to its whole-buffer region; a State exposes its current buffer as the read region and
its next buffer as the write region. These free functions let the Reads/Writes wrappers accept
handles uniformly. A BufferRegion, such as buf.region({off, len}), passes through, so a
caller can name a sub-range to read or write. A bare pointer is not a handle and names nothing:
the caller writes `Reads(BufferRegion(buffer.handle()))` for a Buffer, or
`Reads(recorder.borrowed_region(pointer, bytes).value())` for memory the recorder borrows.

### liveness_of

liveness_of() returns the liveness observer of a tracked handle. A Buffer or State yields its token
observer; a bare BufferRegion (a raw sub-range the caller manages) yields an empty observer, so
only typed handles are watched.

### gather_life

gather_life() appends a handle's observer only when it watches an allocation. Empty
observers (raw regions) never enter the list, so a later expired() test means a once-live handle was
freed, not "never tracked".

## dynamic.hpp

### Dynamic

A Dynamic is passed as the leading argument to add() to make a node's iteration size or its
participation vary every step without recompiling the graph. when() gates whether the node runs at
all (a sleeping island, an LOD-disabled system); sized() sets how many elements it iterates, which
must stay within the capacity its buffers were allocated for. The two compose as
when(pred).sized(count). Each provider is called once per step, in StepMachinery::before_step(),
on the thread that called run() or run_async(), before the step is submitted. A `RunBatch` on the
worker pool calls it on a pool thread for every step after the first. The compiled topology is reused
across steps and the graph compiles exactly once.

A provider reads host state that no kernel of the same run writes. On the chain and in a replay,
run(n) submits its steps back to back, so a provider is called while the steps before may still run.
A count or a base that a kernel computes comes through sized_from_device() and based_at_device(). A
graph with a before_each_step() hook ends each step before it calls the hook and the providers of
the next. A `RunBatch` ends each step before it asks a provider for the next one.

The providers are stored in allocation-free Delegate slots, so a Dynamic is move-only (a
stored provider has one owner). A caller builds one from a when()/sized() temporary and passes it
straight to add(), or moves a named Dynamic into the call with std::move.

The controls are private. A caller sets them through the members and the free builders, and the
recording code reads them through Detail::DynamicAccess, so the way a Dynamic stores a control can
change without a caller or an emitter noticing.

### Members and free builders

Each control has one member, named after what it sets: when(), sized(), sized_from_device(),
based_at(), based_at_device(). The free function of the same name builds an empty Dynamic and calls
the member, so `when(p).sized(c)` and `Dynamic d; d.when(p).sized(c);` run the same code and a
device slot passes the same check on both paths.

The members are ref-qualified so a move-only Dynamic chains in both shapes. On a named Dynamic the
lvalue overload returns a reference. Inline, as in when(p).sized(c), the rvalue overload calls the
lvalue one and returns by value, so the result moves straight into add()'s by-value parameter.

The free builders are `[[nodiscard]]`: a Dynamic that is built and dropped does nothing. The members
are not, because a chain on a named Dynamic drops its last reference on purpose.

### One source per control

The live size has two possible sources, a host provider and a device slot, and so does the base.
The member that sets one source clears the other, so the source set last decides.

### checked_device_slot and DeviceSlot

checked_device_slot() is the one check a device slot passes, for sized_from_device(),
based_at_device() and LateCount::from_device() alike: the buffer is not Residency::Planned, which
has no address, and the index is inside it. A slot may lie in device, shared or host memory, because
the consuming kernel reads it on its own device, where the node's pointer table binds the slot's
buffer like any other operand. It returns a DeviceSlot: the buffer's first word and the index, which
is what
Internal::Graph::LateBindings stores, and the buffer's liveness observer. The members take the Buffer and
never a bare pointer, because a pointer carries neither a residency nor a size to check.

The observer reaches the recorder with the read region of the slot, so a graph that recorded
sized_from_device(counter) or based_at_device(slot) refuses to run with `DanglingResource` once
that buffer is destroyed. slot_buffer_key() returns the dependency key of the slot's buffer and
holds the one const_cast from the read-only word pointer.

### sized_from_device

sized() takes a count the host knows at the step boundary. sized_from_device() takes a count a
kernel of the same step writes. A broadphase writes its pair count and the narrowphase must iterate
exactly that many. That number does not exist yet when the step boundary runs, so a host-side
provider cannot supply it without a mid-step readback or a second run.

The count is instead read from the device slot inside the node's kernel (`late_window.hpp`), not at
dispatch: the dispatch reads only the slot's address. A node the scheduler released at its
predecessor's submit can therefore be dispatched before the predecessors' events complete; its
command group waits for the last one's event on the device, so the kernel still sees what the
predecessor wrote. The task that consumes the count is ordered after whoever writes `counter`,
because add() registers `counter` as one of its reads.

Two constraints are enforced in code. sized_from_device() refuses a `counter` that has no address
(checked_device_slot(), above). The live count must not exceed the capacity the node was compiled
for; the kernel checks that, and exceeding it fails the run instead of silently truncating the work.

sized_from_device() replaces any sized() provider on the same Dynamic, and sized() replaces the
device slot; when() still composes.

### based_at

sized() says how many elements a node iterates; based_at() says from where. A graph-coloured solver
needs the pair: each colour is a contiguous slice of one constraint buffer, and every colour's
offset shifts as soon as constraints are added or removed. Without based_at() the kernel has to
reach its own work through an index-indirection buffer, paying an extra load per element for
something the launch could have carried for free.

The offset is applied by the runtime, so the callable still receives absolute indices: `kernel(base +
i)` for i in [0, count). The window must fit inside the capacity the node was compiled for; one that
does not fails the run instead of reading past the end.

based_at() composes with when() and with sized() or sized_from_device().

### based_at_device

based_at_device() is the device-sourced form of based_at() and the companion of sized_from_device().
A colouring pass that computes both a slice's offset and its length on the device hands over both
the same way, and the slot is registered as one of the consuming task's reads so the producer is
necessarily ordered first.

It replaces any based_at() provider on the same Dynamic, and based_at() replaces the device slot;
when() and the size controls still compose.

## late_count.hpp

### LateCount

A LateCount names a count that is planned for its capacity when it is recorded and resolved once per
step; the live count must not exceed the capacity. Recorder::resolve() records the node that reads
it.

It has three factories and no public constructor, so a LateCount has exactly one source:

| Factory | Live count | Read |
| --- | --- | --- |
| `fixed(count)` | `count` | never; it is the capacity |
| `from_host(capacity, provider)` | what the provider returns | on the host, when the resolver node is submitted, on the thread that dispatches the node |
| `from_device(capacity, slot, index)` | the word `slot[index]` | in the resolver's kernel, after its producer |

Each factory checks its arguments where it is called, with `SR_VERIFY`, and stops the process on
one that breaks its rule. The capacity must fit a uint32, because a live count is published as a
uint32 word. The provider of from_host() must hold a callable. from_device() runs
checked_device_slot(), so no graph sees a count over a slot without an address or past its buffer.

A from_host() provider and a Dynamic provider are the same type and are called at different
points. The Dynamic one is called before the step, on the thread that called run() or run_async(), or
on a pool thread in a `RunBatch`.
The LateCount one is called inside the step, by late_count_source(), when the resolver node is
submitted; which thread that is depends on the layer that runs the plan. It reads host state that no
kernel of the same run writes, as a Dynamic's does.

### LateCountValue

A LateCountValue pairs a `fixed()` or `from_host()` count with the live value one entry of a
`RunBatch` gives it (api/graph/plumbing/README.md, "Asynchronous runs").

### LateCount::Provider

Provider is Dynamic::CountProvider, a Delegate with 48 bytes of inline storage. A callable is
stored without a heap allocation and a capture larger than 48 bytes fails to compile.

A Delegate is move-only, and a LateCount must copy: Recorder::resolve() takes its counts in a
std::array, and the resolver's replay callable copies that array each time the plan is built. So
from_host() moves the provider into one shared block, and every copy of the LateCount points at it.
That is one allocation per from_host() call and none per step. A step pays one pointer load and one
indirect call for a host count, and neither for a fixed or a device count.

### What from_device keeps

from_device() keeps the DeviceSlot checked_device_slot() returns, the type a Dynamic keeps for
sized_from_device(): the buffer's first word, the index and the buffer's liveness observer. It
keeps no pointer to the Buffer handle. The resolver reads the whole buffer, so it is ordered after
the kernel that writes the count, and a graph whose slot buffer was destroyed is refused with
`DanglingResource` like any other.

### LateCountAccess

Detail::LateCountAccess reads the source of a LateCount for the recording code, as
Detail::DynamicAccess does for a Dynamic.

## The _op literal

`core/operation_id.hpp` of the core module declares `OperationID` in `SushiRuntime` and the `_op`
literal in `SushiRuntime::Literals`, an inline namespace. After `using namespace SushiRuntime;`,
`using namespace SushiRuntime::Literals;` or `using SushiRuntime::operator""_op;` a program writes
`"vec.add"_op` for the OperationID of an operation, which `NodeOptions::operation` takes. The
distributed headers include it, so a worker program that never includes the fluent API has the
literal too.
