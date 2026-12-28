# api/detail

Internals of the fluent API: callable traits, the description of each node shape, late-count
resolution, the per-step machinery and the calls a step driver makes into the library.

The headers of this folder are installed and include no header of the engine. The code that
names an engine type sits in `modules/surface/api/source/`; its private headers are described
here too, each under its own name, and are marked as such.

The sections below record why the code is the way it is. Each one is named after a header and the
symbol or passage it explains, and that header's file block cites this page.

## callable_traits.hpp

### The callable traits

callable_traits.hpp names four callable shapes as C++17 traits over std::is_invocable_v, in
`SushiRuntime::Detail`: a per-element kernel, a range kernel, a raw kernel and a task body. The
first three have two users.
The Recorder chooses between a per-element node and a range node by the first two:
untracked_kernel() by overload, and kernel(count, ...) inside one overload, after accepts_kernel()
has asserted the callable. callable_checks.hpp reads all three in accepts_per_element(),
accepts_kernel() and accepts_raw_kernel(). add() selects its overload by the launch and the access.

is_per_element_v and is_range_kernel_v test a `const std::decay_t<F>&`, as is_launch_kernel_v
does, because the emitters call those kernels as const objects. A `mutable` lambda that captures
state is therefore false for both and stops at the static_assert of its family. A captureless one
converts to a function pointer and stays callable as const. is_raw_kernel_v tests F itself:
raw_node() stores the command group in a std::function, which calls it as a non-const object, so
a `mutable` raw kernel runs. is_task_body_v tests a non-const `std::decay_t<F>&` for the same
reason, and also that the result converts to `sycl::event`; accepts_task() is its one reader.

### views_current

views_current() reads each coupled-input view's current pointer into a plain tuple of `const T*`,
host-side at submit time. A StateView holds the live current/next pointers for the step, so
dereferencing in views_current(), and not in the kernel, lets the device lambda capture raw pointers
and still follow the swap. read_only() makes the conversion to `const T*`, so the kernel of a
coupled rule cannot write a State its node registered as a read.

### read_keys_of_views

read_keys_of_views() gathers the read keys of a tuple of views, in order: the key of a State's
current field is the address `view->current` holds. A coupled rule calls it at every plan build, so
the dependency tracker labels a coupled input with the key the single-State rule gives that field.

## handle_access.hpp

### HandleAccess

HandleAccess is the one place the graph layer reads a data handle's tracking state: the dependency
key of a Buffer, the read and write keys of a State, the liveness observer of either, the view a
State shares with its graphs, and the swap that makes a State's written field current. Buffer and
State name it a friend, so none of these has to be a public member, and a change to how a handle
keeps its key or its token is made in this header and in the handle, with no recording code to
follow. Its member templates are defined against forward declarations of Buffer and State, so the
handles' own headers include it.

view() returns the StateView a State owns (api/data/README.md), and a new empty view for a State
that owns no memory, so a caller never holds a null pointer. advance(State&) swaps the two fields
and writes the swap into the view; it is the only place a State is swapped. advance(StateView&) and
resync(StateView&) are what a step hook calls: each reaches the State through `view.owner`, which
the State keeps pointed at itself across a move, and does nothing once the State is gone. A hook
therefore holds the view and never a `State<T>*`.

construct() calls a private constructor of either handle. Runtime and Interop do not need it, since
they are friends of the handles; it serves code that builds a handle without a runtime, which today
is the unit test of the adopting constructor (`tests/surface/api/data/test_buffer.cpp`).

## run_report_builder.hpp

A private header of `source/`.

### fill_run_report

fill_run_report() maps scheduler counters and device placement onto the public RunReport structure.
The report holds the outcome, the task count, the NUMA and the distributed counts; no timing, which
reaches an observer through the `RunObservation`, and the profiler through zones, values and counters.
`before` and `after` are the scheduler execution metrics snapshotted before the run started and
after it completed; `funnelled` is true when `tasks_funnelled` moved between them. It writes into a
caller-owned report so a steady-state tick can hand back the same object every run: `report` is reset
first, which keeps the vector storage the previous run allocated.

### Device class attribution

fill_run_report() attributes every task of the run to the device class of device 0, the default
queue. It does not attribute tasks per device.

It asks the runtime's own inventory for the device class, not SYCL. fill_run_report() runs on every
tick, including the steady-state loop that run(RunReport&) promises will not allocate, and asking
SYCL could not keep that promise portably: queue::get_device() returns a device by value, and the
cost of that construction belongs to the SYCL runtime; oneAPI's libsycl allocates once per call. The
device class of a queue is fixed for the life of the context, so the inventory's answer is the one
SYCL would give.

## step_machinery.hpp

### StepMachinery

Both the static Graph and the DynamicGraph composer drive the same compile-once, replay-many loop,
and both need the identical four per-step hook lists run in the identical order. StepMachinery owns
those lists, plus the State double-buffer bookkeeping that produces them. The ordering invariant is:
re-point the live fields, refresh late-bound controls, execute, then advance every State. It
lives in one place instead of being copied into each driver.

The building side (view_for / register_advance / register_binding_updater) is used by Graph's add()
overloads as they record tasks. The driving side (resync / before_step / after_step) is used by both
drivers. The aggregation side (reset_updaters / aggregate_from) lets DynamicGraph gather every live
region's hooks into one before a run.

### StepHook

A StepHook is a per-step hook stored without heap allocation. Its capacity is derived from the
largest hook and not written as a literal: a binding updater captures a whole Dynamic (one provider
slot per late-bound control), a LateBindings shared pointer, the node's capacity and the address of
its fault record, so adding a control widens the capacity automatically instead of tripping
Delegate's static_assert in every translation unit.

### view_for

view_for() returns the view the State owns, through HandleAccess::view(), and registers that view's
resync the first time this machinery sees it. It creates no view for a State that owns memory.
Every kernel touching a State captures the same view, so one advance keeps all references current.
Correct coupled (multi-field) updates rest on that.

### register_advance

register_advance() registers the once-per-step advance for a written State. The hook captures the
view and calls HandleAccess::advance() on it. It deduplicates by view, which a move does not change,
so a State advances exactly once per step (one update rule per field).

### advances

advances() returns whether a step of this machinery, or of one it aggregated, advances the State that owns a
view. The check of host accesses in a debug build asks it (`../data/README.md`).

### register_binding_updater

register_binding_updater() wires a Dynamic's providers to a node's bindings: it pushes a per-step
updater that polls when()/sized() on the driver thread and stores the results into the shared block
the kernel and scheduler read. It is skipped when the Dynamic carries no providers, because the
defaults (always enabled, full range) already hold, so an unused tag costs nothing. It is defined
in `source/step_machinery.cpp`, because the block is the engine's `LateBindings` and the header
holds it as a `LateControls`. The updater keeps the engine's pointer, converted once when it is
registered.

The updater then checks the window the providers left. One the host states whole, of a node the step
runs, that does not fit the node's capacity is written to the node's fault record there, on the host
and before the step, so the scheduler, the chain and a replay report the same fault. A window with a
device slot is known only to the node's kernel, which checks it.

### reset_updaters

reset_updaters() clears this machinery's aggregation of other machineries. A composer calls it and
then re-aggregates the live regions before a run. A region's own hooks are untouched, since the
region still owns them.

### aggregate_from

aggregate_from() references another machinery's per-step hooks from this one, so a composer drives
every live region's hooks without copying them (the hooks are move-only). The referenced machinery
must outlive every run driven through this one. It is the region's own, owned for the region's
lifetime.

## before_step_hooks.hpp

### BeforeStepHooks

BeforeStepHooks owns the hooks a caller gave a graph through before_each_step() and runs them in
the order they were added. It is apart from StepMachinery on purpose: StepMachinery belongs to
the recorded work and is rebuilt by Recorder::clear(), and a DynamicGraph aggregates one per
region, while these hooks belong to the graph and are the caller's.

A hook is stored in a Delegate of 64 bytes, with no allocation for the callable. add() holds a
callable that is larger, over-aligned or whose move may throw through a `std::unique_ptr`
inside the Delegate, so every callable is accepted and only the ones that do not fit pay an
allocation, once, when they are added. The list is a vector, so the first hook allocates the
list.

## emit_dynamic.hpp

### make_late_bindings

make_late_bindings() creates the per-step controls of a late-bound node and points them at a
Dynamic's device count slot and device base slot. For each slot the Dynamic has, it registers the
slot as a read and hands the caller the liveness observer of the slot's buffer. The read region
orders the node behind whoever writes the slot, and the caller did not have to name it. The
observer goes to Recorder::record() with the node's other observers, so a run after the buffer
was destroyed is refused with `DanglingResource`. The controls are the engine's `LateBindings`,
which the header forward-declares; the function is defined in `source/emit_dynamic.cpp`.

### with_device_slots

with_device_slots() appends a Dynamic's device count slot, then its device base slot, to a
described node's `pointer_handles` and `pointer_homes`; a Dynamic with no device slot adds
nothing. The recorder wraps every dynamic description in it, so the node gets a `KernelPointers`
table, and read_late_window() takes each slot's address from the table the dispatching node bound,
or the recorded address when no table is open. The description stays not `rebindable`: the
kernel body captured addresses of its own, so the node is fixed to its home device. The function
is defined in `source/emit_dynamic.cpp`.

### register_device_slot

register_device_slot() names one four-byte slot as a read of the node that will consume it. It names
just the one element, not the whole buffer, so two nodes reading different slots out of one buffer
stay unordered against each other. It appends the slot's observer in the same call, so no caller
can register the read and leave the buffer unwatched.

## callable_checks.hpp

### One static_assert per family

No overload of add() is enabled by the signature of its callable. An overload set constrained
that way answers a wrong callable with "no matching member function" and every overload as a
candidate, and an unconstrained variadic form fails inside a SYCL parallel_for.

add() selects an overload by its launch and its access, and hands the callable to one
accepts_*() function of this header. Each holds one static_assert whose text states the signature
the family expects. A wrong callable produces that sentence as its one error, with a note that
points at the caller's add() line.

| Function | Family |
| --- | --- |
| accepts_kernel | add(launch, reads, writes, kernel), add_untracked(launch, kernel) |
| accepts_captured_kernel, accepts_captures | add(launch, In/Out/InOut..., kernel) |
| accepts_state_rule | add_rule(state, kernel), add_rule(launch, state, kernel), add_dynamic(Dynamic, state, kernel) |
| accepts_coupled_rule | add_coupled(Coupled, kernel), add_coupled(launch, Coupled, kernel) |
| accepts_per_element | add_dynamic(Dynamic, capacity, reads, writes, kernel) |
| accepts_raw_kernel | add(reads, writes, kernel), add_untracked(kernel), add_untracked(On, kernel) |
| accepts_task | add_task(reads, writes, body) |
| accepts_host_task, accepts_extension | add_host, extend |
| accepts_step_hook | before_each_step(hook) |

Each function returns what it asserted. The overload records inside `if constexpr` on that
value, so after a failed assertion the recording call is not instantiated and the caller reads
one error instead of the assertion followed by a chain from inside the emitter.

### is_launch_kernel_v

is_launch_kernel_v\<Launch, F, Extra...> says whether a launch can call `kernel(index, extra...)`,
where the index is the one that launch hands over. It is specialised once per launch, so every
family checks the index the same way and a new launch adds one specialisation. An NdRange accepts
two shapes, with and without the shifted id. The callable is tested as a const object because a
SYCL kernel is called through a const reference.

## device_pass.hpp

### require_device_pass

require_device_pass<Kernel>() is called first by each template that hands a kernel to the
handler: the three submit_launch() overloads, submit_live_range(), submit_late_window(),
device_sized_node() and late_count_resolver_node(). Its `static_assert` fails when the DPC++
headers are compiled without `-fsycl`, which is when `SYCL_LANGUAGE_VERSION` is undefined, and when
SushiSYCL's are, which say so with `SUSHISYCL_COMPILES_KERNELS`. Such a
unit emits no device image, so its kernel would be missing at run time; the assertion moves that
failure to the build. compiled_for_device_v<Kernel> is the answer it asserts, true on every other
toolchain. A kernel the caller launches itself, through raw_kernel() or a queue, is not covered;
in this repository `tools/layering/check_device_sources.py` covers it.

## emit_launch.hpp

### Launch traits

is_launch_v tells a launch from every other first argument of add(), which is how the overloads
that start with a launch are told from those that start with a State, a Coupled, a Dynamic or an
OperationID. Any integer other than bool counts as an element count, so `add(1024, ...)` and
`add(buffer.size(), ...)` both compile; launch_of() turns it into the std::size_t the emitters
record.

### submit_launch

submit_launch() is the one parallel_for of each launch. Every emitter that runs a kernel over a
launch calls it with the values the kernel receives after its index: none for a plain kernel, the
capture pointers, or the State fields. A launch is therefore written once, and add_rule(NdRange,
state, kernel) or add(count, In(a), kernel) exist because the emitters are generic over it. The
Extent form adds the origin to each id. The NdRange form adds it only for a kernel that takes the id
as a second parameter. The addition is shifted_id(), a function of plain ids that a small test calls
without a device; no NdRange runs on the host.

### run_launch_on_host and host_form_of

run_launch_on_host() is submit_launch() on the calling thread: a loop over the count, or over the
Extent with the last dimension fastest and the origin added, handing the kernel the same values
after its index. host_form_of() wraps it into the `host_form` a node carries for a host runtime.
An NdRange has none, since an nd_item cannot be built on the host. The State and capture emitters
build their host form inline, so it reads the State's fields at each run as the command group does.

### launch_reach and launch_refusal

A State rule or a coupled rule hands its kernel the fields of a State, so the recorder knows the
size the kernel indexes into and compares the launch with it when the rule is recorded.
launch_refusal() returns an `InvalidGraph` error naming the call, the rule, the launch with its
origin and the size it was compared with, or nothing for a launch that fits. The recorder keeps
the error as its refusal and records nothing.

launch_reach() is the bound compared. A count reaches its own value. A rank-1 Extent or NdRange
reaches origin plus size, because its kernel indexes with the id it is handed. A higher rank
reaches its work-item count: the runtime does not know how the kernel folds an N-D id into the
field, so the count is the largest bound that never refuses a correct graph. A 2-D launch at an
origin whose kernel indexes with the unshifted position still passes this check and is the
caller's to get right.

saturated_reach() computes origin plus size and returns SIZE_MAX when the sum does not fit a
std::size_t. An origin near SIZE_MAX would otherwise wrap to a small reach and pass the
comparison; SIZE_MAX is larger than any handle, so the launch is refused.

A launch that names its data with Reads and Writes or with captures is not compared. A region can
be a window of a buffer and a kernel can stride, so the element count of the handle does not
bound the index the way a State's does.

## emit_*.hpp

### Node descriptions

Each emit header builds the NodeDescription of one node shape. The template takes the caller's
kernel, wraps it once in the `std::function` the engine runs (a command group, a queue body or a
worker body), and fills the regions, the width and the few fields its kind needs. The header
needs `sycl::handler` and the vocabulary types and nothing of the engine. None of the templates
knows the Recorder, so a shape can be read, changed or added without touching the recording
state.

The builders are generic over the launch: launch_node, untracked_launch_node, captured_node,
state_launch_node and coupled_launch_node each take a count, an Extent or an NdRange and call
submit_launch(). A rule over the whole field has no builder of its own: the Recorder passes the
State's size as the count.

The work is built at record time and copied at each plan build. The kernel's own type is gone
after the record call returns; the per-element path stays a template inside the command group, so
device code is what it was when the kernel was copied per plan build.

### Launch width

Every builder that knows how many work-items its node launches writes that number in
NodeDescription::width, which the library bakes on Node::baked_width and a profiled run reports
as the node's launched width. A width stated through NodeOptions replaces the one in the table on
every shape: apply_stamp() writes it after the node is added.

| Builder | Width described |
| --- | --- |
| launch_node, captured_node, state_launch_node, coupled_launch_node, untracked_launch_node | launch_count() of the launch |
| range_node, untracked_range_node | the count |
| raw_node, operand_raw_node, task_node, host_node, device_sized_node, late_count_resolver_node | the width NodeOptions states |
| dynamic_node | the width NodeOptions states, or the capacity |
| dynamic_state_node | the State's size |
| untracked_raw_node | none |

untracked_raw_node() describes none: a raw command group submits its own work and takes no
launch, so its width is the one NodeOptions states, or unknown. device_sized_node() describes
only a stated width: its capacity is an upper bound, and a node with no late binding reports
its baked width as its live width too, which the capacity is not.

### task_node

task_node() describes a node of kind Task, which the library adds with TaskGraph::add_task() and a
host-side work only, the engine's form for a body that receives the queue. The engine calls such
a node "host" because the body runs on a worker thread; the node still counts as one that submits
device work, so the chain layer takes it. The body is wrapped in a QueueWork explicitly:
add_task() has a second overload that takes a device work first, and a generic lambda would
convert to both.

operand_task_node() describes the same node with the handles of the operands its body reads, in
order. It leaves `pointer_homes` empty, since a task names no address; attach_kernel_pointers()
then reads each home from the residency directory. It marks the description `rebindable` when it
names any handle, and the body reads its pointers through `bound_operands()`. operand_raw_node()
does the same for a raw command group.

### State builders

state_launch_node(view, launch, kernel), coupled_launch_node(out_view, views, launch, kernel)
and dynamic_state_node(view, capacity, ...) take the
State's view and no `State<T>*`, so a rule does not depend on where the State object lives. A
State's size does not change after it is allocated, so it is passed by value. The keys of a State
swap at every step, so the description carries no region: its `state_access` callable names them
at each plan build, from the view. The read key is the address in `view->current` and the write
key the address in `view->next`. The State keeps its view written (api/data/README.md), so a
plan build needs no resync before it.

### untracked_launch_node

An untracked node names no region, so its description states the device, which the library
passes to Node::place_on(). The device is always stated, device 0 included, so the node's
placement does not depend on what the engine does with a node that states none.

### captured_access

captured_access() turns a list of In, Out and InOut captures into the Access the node is ordered
by. It lives with the captured builder so that the builder surface's capture overload only splits
its argument pack.

### captured_node and bound_pointers

captured_node() takes the handle of each pointer, in pointer order, and keeps the handles and the
recorded addresses in `pointer_handles` and `pointer_homes`. Its command group and its host form
pass the pointers through bound_pointers() (`bound_pointers.hpp`), which returns the operands the
dispatching node bound on its device (`modules/engine/task/README.md`, "The pointers a kernel
receives"), cast to the type of each pointer, or the recorded pointers when no node bound one. The
operands are read through `dispatch_pointer_table()`, defined in `source/bound_pointers.cpp` over
`bound_operands()`, so no public header names an engine type and no second copy of the table exists.
The cast to each pointer's type is the launch's own: it holds the types it recorded, so the view is
read untyped there. captured_node() sets `NodeDescription::rebindable`, since its
kernel reads no address but the bound ones.

### late_count_resolver_node

late_count_resolver_node() describes the one task that resolves K late counts. A host count is
baked in when the task is submitted. A device count is read in the kernel, and a value past its
capacity becomes zero and a fault record (docs/design/GRAPH_REPLAY/README.md §D.2). A host count past
its capacity is written to the fault record on the host, and the fill does not run.

Its host form resolves the same counts on the calling thread and runs the fill once. A device
count slot is host memory on a host runtime, so the form reads it as the kernel would.

### device_sized_node

device_sized_node() describes a node launched at its capacity that reads its live width and words
on device. run_device_sized_item() is the body of one work-item, which the kernel and the host
form share: the host form loops over the capacity on the calling thread.

## node_description.hpp

### NodeDescription

A NodeDescription is what crosses from the header templates into the compiled library: the
regions read and written, the work with its type erased, the width, and a NodeKind. It is one
closed struct. The fields a kind does not use stay at their defaults.

| Kind | Added with | Fields beyond regions, work and width |
| --- | --- | --- |
| Kernel | `add_node(work, reads, writes)` | `pointer_handles`, `pointer_homes` for a captured launch |
| Untracked | `add_node(work)`, then `place_on(device)` | `device` |
| Task | `add_task(reads, writes, queue work)` | `pointer_handles` for a task bound by handle |
| Host | `add_native(reads, writes, worker work)` | none |
| State | `add_node` with the regions `state_access` names | `state_access`, `live` |
| Dynamic | `add_node` with `bindings` | `bindings` |
| DynamicState | `add_node` with the named regions and `bindings` | `state_access`, `live`, `bindings` |

A launch sized on the device and the late-count resolver are of kind Kernel: what sets them apart
is inside the command group their header builds.

`submit_form` says what a recorded command graph may keep of the node's submission, and the library
copies it onto `Node::submit_form`. A launch, a captured launch and a raw command group are `Fixed`,
an `add_dynamic` window is `LateWindow`, a launch sized on the device is `DeviceSized`, and every
other description stays `StepBound`, which a recording refuses (`docs/design/GRAPH_REPLAY/README.md`,
"What a recording refuses"). `resolver_submit_form()` picks the form of a late-count resolver: `Fixed`,
unless a host provider feeds one of its counts, which must be asked at every step.

`fingerprint` is the `CaptureFingerprint` of the closure the node runs, which the library copies onto
`Node::capture_fingerprint` when it adds or rebinds the node and resets when it releases the work.
`launch_node()` and `untracked_launch_node()` fingerprint their launch group, and `captured_node()`
its body, its launch and the home of each pointer it binds. Each keeps the bytes when every part is
trivially copyable and fits, so a reuse with the same captures keeps a replay's recording.
`dynamic_node()` fingerprints the type of its group only, as the group holds its controls by
pointer. A range node and a raw command group leave it empty: their host code picks the kernel at
submit, so a replay records them again at each reuse (`docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md`,
phase 19).

### LiveFields

A State rule that names an operation may be run by something other than the local pool, and
whatever runs it must know which field is current at that step. LiveFields holds two shared
lists of addresses: the current field of every State the rule reads, the one written first, and
the next field of the State written. The description of a State rule carries them, and the
library hands them to the node with `Node::set_live_io()` after it adds the node. A rule that
names no operation carries null lists and its node is left as it was added. The Recorder builds
the lists and registers the hook that rewrites them before each step, because the fields swap at
every step.

### K_NO_REGISTRATION

K_NO_REGISTRATION is the value Graph and DynamicGraph return for a rule that has no registration
index yet. `source/node_emitters.cpp` asserts at compile time that it equals the engine's
`TaskGraph::K_NO_REGISTRATION`.

## node_emitters.hpp

A private header of `source/`.

### add_described_node

add_described_node() adds one described node to the engine's graph. A table holds one function
per NodeKind, in enumerator order, and the call indexes it; a `static_assert` ties the table's
length to the last enumerator. A new kind is one enumerator, one function and one table entry,
and no header template of another kind changes.

### attach_kernel_pointers

attach_kernel_pointers() gives a node with pointers its `KernelPointers`, after RecorderReplay
adds it: a capture launch, a task bound by handle, and a dynamic node with device slots. It reads the residency directory
and builds each slot with `make_kernel_pointer_slot()`, taking the home from the directory when which finds the home device and decides
whether the home is host visible (`modules/engine/task/README.md`, "The pointers a kernel
receives"). A buffer with no device instance there, such as a planned buffer, has no home device
and is resolved at every dispatch.

add_described_node() writes `Node::kernel_addressing` from `NodeDescription::rebindable`: a
capture launch and a task bound by handle set it, so only they may run away from the home of their
data. Every
other kind is `FixedToHome`, and `placement_of()` refuses it on a device where its raw addresses
do not hold: another SYCL context, or a sibling device when one of its regions is device USM.

### apply_stamp

apply_stamp() writes a NodeStamp on the node just added, once per plan build, and writes only
what was stated. A kind's function therefore needs no parameter for a name, an operation or a
parameter list, and a kind added later gets all three with no code of its own.

### shape_of, has_shape and rebind_described_node

shape_of() returns the `NodeShape` of a description and its stamp: kind, whether a host form is
given, submit form, rebindable, width, device, read and write regions (a State kind's from its
`state_access`), whether controls exist and their device count and base words, whether live fields
exist, kernel pointer handles and homes, and every field of the stamp. The split is kept as a
copy of the `NodeSplit`, which is data and holds nothing of the recording, and two splits compare
with `operator==`, so a node with an equal split is reused and one that differs in any field is
compiled. has_shape() compares a kept shape with a
description; it reads a State rule's regions into a `ShapeScratch` whose capacity is kept. Each
NodeKind has one row in `K_KINDS` holding its emitter, its rebind and what it reads.
rebind_described_node() runs the row's rebind (work, controls, live fields), replaces the host
form, clears what an offload coordinator prepared and drops the kernel pointer table for
attach_kernel_pointers() to build again. release_described_work() frees all of them. They sit
beside add_described_node() so that a field an
emitter copies is either in the shape or in the work.

## step_run.hpp

### StepTarget

A StepDriver is a class template over the graph that owns it; the loops that run a plan are not.
StepTarget is what the template hands the library for one call: the runtime, the plan, the
per-step hooks, the node count, whether the graph allows a chain and a replay, the graph's run
placement policy or null, and a function pointer that restores the plan's run state. The pointers
are borrowed for the call.

### StepPredicate

run_for() and run_until() take a stop test of any type. StepPredicate refers to it through one
object pointer and one function pointer, so run_steps() is a plain function and a step costs one
indirect call for the test and one for the rearm, against a floor of several microseconds per
node.

### run_steps

run_steps() keeps the books of a blocking run and leaves the steps to two private units of
`source/`, which [step_layers.md](../../../../source/step_layers.md) describes: choose_run_layer()
picks the layer and run_layer_steps() drives it. With a caller's hook
registered the chain waits after every step, because a hook may write what a kernel reads.

run_steps() is the stage zone `run.steps`. At its end it writes the counters `run.tasks`, `run.steals`,
`transfer.h2d_bytes` and `transfer.d2h_bytes`, which only the runtime sees, and the engine's worker
values; the explicit transfer bytes are the difference of the context's cumulative counters over the run.
It then hands the run's observation to the runtime's observers when any is added: with the records, the
pairings and the drop counts when the run was timed, and with the node table alone when the observer was
added after the run was armed. Each run reads the runtime's answer once, when it is armed. A run that failed hands over nothing. A step that failed and that nobody waited for is logged by `log_dropped_outcome()`. An asynchronous step is
different: `submit_step()` starts it through the engine's `submit_observed()`, so the sentinel hands the
observation over when the step's device work completes, and `finish_step()` fills the report. Both
drivers feed the ledger of the graph's own partition session, which `StepTarget::partition` names, through
`measure_partitioned_run()`: run_steps() with its steps and seconds, `finish_step()` with one step and the
seconds since `submit_step()` read the engine clock. At a horizon its run passed, `fold_partition_ledger()`
rebalances that graph's session only.

Last, run_steps() advances the runtime's `CoherenceHorizon` by the steps it ran, and `finish_step()` by
one, so the directory's coherence history is retired every `K_STEPS_PER_HORIZON` steps. Both are
called after every step has ended, when no plan is being made, and both step drivers, of `Graph` and
of `DynamicGraph`, end in them.

## device_slot_check.hpp

A private header of `source/`.

### device_slot_refusal

A slot may lie in host, shared or device USM: the kernel that consumes it reads it on its own device,
at the address the node's pointer table binds there. The check asks the residency directory about the
handle of the slot's buffer, which every `DeviceSlot` carries, so a slot at an element's offset is
answered the same as one at the start of the buffer and no address is searched. The kind comes from
`Detail::usm_kind_of()` on the handle. A slot with no address passes. A slot that is no USM, or one
whose handle this runtime does not hold live, is a rule the caller broke: the factories of
`vocabulary/dynamic.hpp` stop on a planned buffer, which has no address, and
Recorder::require_device_slots() stops on a slot of another runtime, for the count slot and then
for the base slot of a Dynamic.

## late_count_resolution.hpp

### late_count_source and read_live_count

A resolver node reads a host count on the host and a device count in its kernel.
late_count_source() runs once per step, when the resolver is submitted. For a device count it copies
the address of the slot and reads nothing. For a host count it calls the provider, and for a fixed
count it takes the capacity. A provider that returns more than the capacity is a fault driven by
run-time data: late_count_source() writes a K_DEVICE_FAULT_LATE_COUNT record and resolves the
count to zero, so the fill still runs and the nodes that depend on it run with no work.
read_live_count() runs in the kernel: it reads the slot, and a value above the capacity becomes
zero and the same record.

Neither validates the LateCount. Its factories checked the capacity, the residency of the slot and
the index when the count was built (api/vocabulary/README.md), so a step compares nothing but the
live count with the capacity.

### write_entry_count and clear_entry_count

A batch gives a host count a live value per entry. Each copy of a LateCount shares one
`EntryCountCell`, so the address a recorded resolver captured never changes. write_entry_count()
stores the entry's value there before each of its steps, and late_count_source() takes it in place of
the provider or the fixed count when the resolver is submitted; clear_entry_count() returns the count
to its own source at the next entry and at the batch's end. A device count takes no entry value.

### gather_device_read

gather_device_read() gives a recorder what a device count adds to its resolver: the region of the
slot's buffer as a read, which orders the resolver after the kernel that writes the count, and the
buffer's liveness observer. It returns whether the count has a device slot, so the recorder knows
whether the resolver's fault record must be host USM a kernel can write.

## dotted_name.hpp

### is_dotted_name

`Detail::is_dotted_name()` is the rule `Runtime::placement_scope()` holds a class name to: it is not
empty, does not start or end with `.` and holds no `..`. The call stops the process through `SR_VERIFY`
when it fails; the function decides on the string and stops nothing.

## local_rule_device.hpp

### local_device_under and resolve_scope_device

`local_device_under()` reads a rule against the machine's facts: the device the target names when the
machine has it, none under `Local` and `Wait` when it does not (a local device never appears during a
run), and `absent_refusal()` under `Fail`. `resolve_scope_device()` finds the rule a class and a key
match and gives device 0 when none does or when the rule gives none. `PlacementScope::device()` and
the rule stamp of a node call them, so a test passes a `NodeFacts` and a rule set and needs no runtime.

## device_fault.hpp

### The fault record

A fault record is four words: the kind, the base, the count and the capacity. A node writes its
own record when the data of a step does not fit what the node was planned for, and nothing is
thrown at that point: the writer is a kernel on the device, or host code, which is the step's binding
updater for a window the host states and the resolver's submission for a host count. Once the step
has finished, StepMachinery::take_fault() reads the records through take_device_fault(), which clears
the record and returns an `InvalidGraph` error, and the step driver returns that error from the run.
The States do not advance for a step that faulted.

Every late-bound node and every resolver has a record. One a kernel writes is host USM on the
slot's device; one only host code writes is host memory the recorder owns.

### late_count_overflow

A count over its capacity is found in two places: on the host by late_count_source(), and in the
kernel by read_live_count(). Both write the same record, and late_count_overflow() builds the
error take_device_fault() returns for it, so the two paths report one message.

### saturated_fault_word

A fault record holds uint32 words and the base, count and capacity it reports are std::size_t.
saturated_fault_word() stores a value above UINT32_MAX as UINT32_MAX, so the message never shows
a value modulo 2^32. It is a constexpr comparison with no call, which a device kernel can run.

## plan.hpp and late_controls.hpp

### Plan and LateControls

`Detail::Plan` and `Detail::LateControls` are the names the installed headers give two types of
the engine: the compiled plan a step runs and the per-step controls of a late-bound node. Each
is declared and never defined. A header holds a `Plan*` or a `std::shared_ptr<LateControls>`,
passes it on and reads nothing through it, so the engine can rename or reshape its type without
an installed header changing.

The library converts in one place per type. `engine_handles/plan_access.hpp` defines engine_plan() and
surface_plan(), and `engine_handles/late_controls_access.hpp` defines engine_controls() and
surface_controls(). Each is a pointer cast between the name and the engine's type, inline and
private to `source/`, and a shared pointer keeps its control block. `Detail::Context` of the
`context` module is the third name of the kind, and the `context_access` module converts it.

## late_window.hpp

### LateWindow and read_late_window

The per-step controls of a late-bound node are the engine's `LateBindings`. The header templates
that submit such a node hold them as a `LateControls` pointer and never read through it:
read_late_window() reads the controls once per submit and returns a LateWindow. That is one call
into the library per late-bound node and step, and nothing per element.

A LateWindow holds the three places a control can come from, and the first one present decides: the
device slot a predecessor writes, the words of a recording, the value the host held at the submit.
LateWindow::live_range() applies that order on the host and in a kernel alike, so every layer
resolves a window in one function.

submit_late_window() submits the node from that window. A window the host states launches over its
live range, or as an empty kernel when it does not fit. A window with a device slot, and any window a
recording submits, goes through submit_at_capacity(): the node launches at its capacity, and each
work-item resolves the window on the device and returns when the node is disabled or the item is past
the live count (docs/design/GRAPH_REPLAY/README.md, "Late-bound values under replay"). The kernel
records the fault of a window with a device slot only: the record of any other node is plain host
memory, which a device cannot write.

### LiveRange

A LiveRange is the half-open element window a late-bound node iterates this step: where it starts
and how many elements it covers. fits_capacity() tests the two together, because only their
combination says whether the node stays inside the buffers it was compiled for.

### submit_live_range

submit_live_range() submits a late-bound node's kernel over its live size. A step with nothing to do
is ordinary (a tick with no contacts), and a zero-width parallel_for is not portable across SYCL
backends, so an empty count submits an empty kernel instead: the node still completes and still
releases its successors. It applies the base itself, so a kernel written against absolute indices
stays correct whether or not its node carries one.

### run_late_window_on_host

run_late_window_on_host() is the host form of a late-bound node, the per-step window a dynamic
launch or a dynamic State rule binds. On a host runtime a device slot is host memory, so it reads
the count or base from the slot before the loop, resolves the range through the same
LateWindow::live_range() and calls the kernel once per element. A window that does not fit runs
nothing, and one with a device slot is recorded here as the kernel would record it.

## node_spec.hpp

### NodeSpec

NodeSpecs are the recorded task specifications: each holds the description the library adds to a
fresh backing graph at every plan build. The fluent Graph is the source of truth so it can rebuild
and recompile when mutated. A spec is recorded as {description, stamp, rule}. The name of a rule
lives in the recorder, which owns the text and hands it to every node of the rule when the plan is
built; that is what lets name() attach one after the add() call has already returned.

## recorded_nodes.hpp

### RecordedNodes

RecordedNodes is what Recorder::recorded_nodes() hands out: const references to the recorded
NodeSpecs, the rule names and the ContextHandle. RecorderReplay and RecorderShape read the recorder
through it alone, so neither needs friendship and neither can change the recording.

## node_stamp.hpp

### NodeStamp

A NodeStamp is the part of a NodeOptions a recorded node keeps: the operation, the placement class
and key, the determinism, the promise to order after dependencies, the width, the name and the parameters. It borrows nothing from the
caller: the name points into the recorder's label set, and the parameters are copied into an
inline array of K_MAX_NODE_PARAMETERS words, so recording a node allocates nothing for them.

apply_stamp() of `source/node_emitters.hpp` writes the stamp on the node. K_MAX_NODE_PARAMETERS is
stated here and asserted equal to the engine's `TaskMetadata::K_MAX_PARAMS` at compile time.

### parameters_refusal

parameters_refusal() returns an `InvalidGraph` error for more parameters than a node carries.
Recorder::record() asks it before it touches the recorder, so a refused node leaves no trace.

### split_refusal

split_refusal() returns an `InvalidArgument` error for a `NodeOptions::split` that names no
operation, writes no operand (the runtime then cannot tell which bytes a part writes), has a grain
of 0, folds with no fold operation or carries more than `K_MAX_SPLIT_PARAMETERS` (32) parameter words. It
also refuses a split whose operand map would give a part of `[0, extent)` bytes past 2^64, or
whose `PartCost` over the whole extent, the costliest part, passes 2^64; `RangeMap::fits()` and
`PartCost::fits()` answer both. split_fault() gives the sentence. Recorder::record() asks it with parameters_refusal(), so a
refused node leaves no trace.

## Exception translation

The headers of the surface call `Detail::translate_exceptions()` of `core/error_translation.hpp`
wherever a standard-library or SYCL call may throw: StepDriver::guarded(), Buffer::adopt(),
State::allocate(), Graph::plan() and the vector a read_range() fills.
`modules/foundation/core/README.md` describes the ladder.

## dropped_outcome.hpp

### log_dropped_outcome

log_dropped_outcome() logs at `WARN`, under `sushiruntime.api`, the error of a step that failed and that
nobody waited for, naming the call that settled it. A step that failed is returned to whoever waits for it;
two places settle one nobody did, the destructor of a `RunHandle` and the destruction of a graph with a
step pending, and each calls this function so the outcome is not dropped silently. A step that succeeded
logs nothing.

## graph_id.hpp

### GraphId

GraphId is the identity a graph, a dynamic graph or a plan owner reports from `id()`. It takes the next
value of a process-wide counter that starts at 1, keeps it across a move, and leaves a moved-from value at
0, which no graph in use has. The plan copies it into its node table and into every `RunObservation`, so an
observer can tell the graphs of one runtime apart.

## assertion_logging.hpp

### install_fatal_logging

`Runtime::create` calls `install_fatal_logging()` once per process. It installs an assertion handler
that logs the failed check at `FATAL` under `sushiruntime.api`, with the condition, the message and
the site, and then calls the handler that was installed before it, which by default writes the
standard-error line and lets `fail_assertion()` abort. A check that fails before the first
`Runtime::create`, and one in a test that builds no runtime, still writes to standard error only.
`SushiLog` delivers a `FATAL` record on the calling thread after the queue is drained, so the record
is out before the process ends.

