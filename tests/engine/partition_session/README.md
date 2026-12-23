# partition_session tests

The tests of the `partition_session` module, mirroring `modules/engine/partition_session/`.
`tests/engine/partition_session/CMakeLists.txt` builds them; `sr test` runs them with the rest.

`rebalancing_parts.hpp` holds the rebalancing tests' builders: `runtime_factories()` gives the list
scheduler and the floor, as the runtime does; `speed_store()` builds a `ProfileStore` over one
`round_profile()` per speed; `session_parts()`, `live_session()` and `replay_session()` build a session
that plans live or from a journal; `registry_parts()` builds the parts of a `PartitionSessions`;
`step_dispatches()` gives one dispatch per listed device; and `measure_step()` adds one measured step of
the plan in force to a session.

## test_rebalance_decision.cpp

`Small_RebalanceDecision` is one row per case against a plan modelled at one second and a floor at 1.5:
nothing measured or a time within the 10% margin keeps; a slower device replans; a step above the
floor tries the floor unless the floor is in force or the pair was tried; a floor on trial stays when it
measured faster and leaves when it did not. `Small_RebalanceDecisionParts` keeps every device at its
model and replans for a part modelled at 0.5 s that took 0.56 s, and keeps for one that took 0.54 s.

## test_placement_journal.cpp

Appending numbers the entries in order. Parsing the text gives the same entries and writing them gives
the same bytes; an unknown reason is refused with its line. `Medium_PlacementJournal` appends to a file,
which holds exactly the text of the entries and reads back to them.

## test_journal_replay.cpp

A session over three devices partitions, replans for a throttled device and tries the floor. Every
journal entry replays to the assignment it records, a journal read back from its text gives the same
bytes and the same placements, and another problem is refused with `InvalidArgument`.

## test_graph_partition_problem.cpp

`Small_GraphPartitionProblem` builds a writer of a planned buffer and a `FixedToHome` reader that writes
a buffer device 1 owns: the owned buffer keeps its device and the other is planned, the reader waits on
the writer for the bytes it reads, the reader stays on its owner's device, a node that declares a split
carries its axis and extent, its operand maps name the buffers of the node's kernel pointers and its
`PartCost` is kept, a map over an operand past the node's pointers is refused with `InvalidArgument`,
a node a placement rule matched counts as placed by the consumer, a late-bound node that declares a
split carries none, and a `Borrowed` buffer is left out. A split is local while the executors behind a
link lack a buffer of the node's kernel, one no operand map names included, and is not when they know
both or when there are none.

## test_partition_apply.cpp

`Small_PartitionApply` partitions a three-node chain of planned buffers over two devices: each node is
put on its assigned device, which is the home the assignment gives the buffer it writes first. An
assignment of another graph, or one naming a device the problem lacks, is refused and changes no node.
A cut node gets each part on the index of its device with its byte ranges; a part on a device the
problem lacks is refused and changes no node; a part on a `WorkerDevice` keeps that worker and device
and is never given a local index; a node an earlier partition placed counts as free in
the next problem.

## test_partition_ledger.cpp

Figures come per step: the measured step, each device's dispatch time and the copies into a device by
path; a copy into a space with no device is left out, and a ledger with no step measures nothing.
`take_horizon()` gives the dispatches since the last take, once.
`Medium_PartitionLedger` writes a profile file: a second run reads the throughput the first one folded, smoothed as the fold gives it,
and a ledger with nothing unfolded leaves the file alone.

## test_partition_session.cpp

A session with no plan reports nothing and drops a run. An unfitting job is refused with each pool's
shortfall, in the error and in the report. The report of the plan in force carries the measured step,
each device's measured time and the floor's step; a run of another problem is dropped and counted; a new
plan starts an empty ledger; and the report counts only the copies made since its plan was put in force.

Rebalancing runs over two equal devices with one independent node each. A device measured at five
times its model loses its node at the first horizon, and the horizon leaves the measured throughput in
the profiles in memory. A step three times the floor's model, with every device at its model, puts the
floor on trial and keeps it at the second horizon; a floor that measures slower gives the plan back and
is not tried again. Every plan put in force is journalled and raises the generation. A replaying
session puts each journalled plan in force at the horizon it was made at, an entry with no horizon at the
next one, and refuses another problem naming the entry.

## test_partition_sessions.cpp

A registry with no profiles and no journal opens nothing. A registry left at its default sharing,
`Off`, never builds its scheduler, which a counting factory shows. With sharing off a registry that holds
profiles opens nothing either, so every node runs whole; with sharing on over a store seeded after
creation and no journal base, a graph opens a live session that partitions. Two graphs keep their own plans and reports,
and the runtime's report is the one of the graph that partitioned last. A run of one graph handed to the
other's session is dropped there. A journal is replayed by the graph whose first problem it opens with;
a journal given after that graph opened, or one with no first partition, is refused. A graph's journal
file is named by its first problem hash and its occurrence. `Medium_PartitionSessions` writes two
journals for two graphs, each holding its own plan.

## test_live_plan_source.cpp

The first plan is the scheduler's answer priced by the profiles in memory; a horizon of a throttled device
replans and folds a smoothed throughput into the shared profiles; a source plans with what another session folded after it was
built.

## test_journal_plan_source.cpp

The first plan is the one the first entry records; a horizon no entry names keeps the plan; the horizon
an entry names puts its plan in force with its reason; a first plan from an entry of another reason, or
from an exhausted journal, is refused.

## test_part_delivery.cpp

`deliver_part_records()` over two part records on two devices gives two observations with `is_part`
set, each part's device and operations and its 5 ms run, and folds a 2 ms launch latency for each
device into the store. A part whose device has no clock pairing keeps its observation and gives no
latency. Through a live session over two equal devices, part times five times slower on the second
device shrink its share of the split node in the plan after the next rebalance.

## test_profile_store.cpp

A store over no model holds none; a fold replaces the model every reader sees and leaves the old one
whole, with each entry moved the smoothing weight of the way to the measured throughput; a fold of nothing keeps the model; two threads folding at once both reach the model. A seed fills only
a store with no model. An unmeasured kind reads the static profile's rate (`round_profile(1.0)`: 0.5 s
for 1000 generic operations, 0.125 s compute-bound) and an unprofiled device gives an empty curve; after a
fold of eight 125-operation dispatches of 0.3125 s, the curve and `dispatch_seconds()` read the bucket.
A `ListSchedulingPartitioner` over the store, fed parts that run three times faster on the first
device, cuts 100 rows 75 to 25 though the static profiles are equal.

## test_transfer_path_tally.cpp

Copies are counted by destination and `TransferPathID`, two paths of one name apart, each copy reaches the next observer, and `clear()` forgets
every tally.

## test_linked_executor_source.cpp

`PartitionSessions` given a `LinkedExecutorSource` that lists one device of worker 4 behind a
`MeasuredLink` plans over local devices only while sharing is `Off`; with `Time` it plans over one
device more, the last, on worker 4. `linked_generation()` and the generation of
`planning_executors()` are the source's 7 while sharing is on, and zero with sharing `Off` or no
source. A source that lists nothing leaves the plan without one and still gives its generation.

## compile_partition_session_log_category.cpp, compile_partitioner_factory.cpp, compile_plan_source.cpp and compile_planning_executors.cpp

Each file includes one header alone.
