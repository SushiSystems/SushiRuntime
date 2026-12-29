# lane_planning

**Describes:** `modules/engine/execution/include/SushiRuntime/execution/chain_dag.hpp`, `modules/engine/execution/include/SushiRuntime/execution/lane_plan.hpp`, `modules/engine/execution/include/SushiRuntime/execution/lane_planner.hpp`, `modules/engine/execution/include/SushiRuntime/execution/costed_lane_planner.hpp`, `modules/engine/execution/include/SushiRuntime/execution/fixed_lane_planner.hpp`, `modules/engine/execution/source/lane_schedule.cpp`, `modules/engine/execution/include/SushiRuntime/execution/replay_price.hpp`, `modules/engine/execution/include/SushiRuntime/execution/replay_costs.hpp`, `modules/engine/execution/source/probed_replay_costs.cpp`, `modules/engine/execution/source/ledger_node_costs.cpp`, `modules/engine/execution/source/wave_node_costs.cpp`, `modules/engine/execution/source/lane_candidates.cpp`, `modules/engine/execution/include/SushiRuntime/execution/lane_race.hpp`, `modules/engine/execution/include/SushiRuntime/execution/drift_watch.hpp`, `modules/engine/execution/include/SushiRuntime/execution/raced_steps.hpp`

How a replayed plan's nodes are laid out on lanes before `ExplicitRecordedGraph` records them
([the replay's page](chain_replay.md)). The lanes and the node costs are designed in
`docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md`, the price of a plan in
`docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md` and the race in
`docs/design/GRAPH_REPLAY/LANE_RACE.md`. The [module README](../README.md) links this page.

## ChainDag

`ChainDag::of()` turns a chained plan's compiled order into dependencies by position: a node's
successor becomes an edge when it comes later in the order. A successor earlier in the order orders
one step after the one before it, which the submissions already order, so it is left out. `width()`
is the most nodes that share one depth of the longest path from a root, which bounds the lanes a
planner can use.

## LanePlan and plan_on_lanes

A `LanePlan` gives each node a lane, the order nodes are recorded in and, for each node, the sources
of the edges recorded into it. `opens_idle` and `closes_idle` say whether an idle kernel is recorded
before the plan's roots and after its sinks. `layout` names the planner's choice for
`RunReport::replay`, and `predicted_ns` is the price below.

`plan_on_lanes()` builds a plan from a lane assignment: each node depends on the node before it on
its lane, and on a predecessor on another lane only when nothing kept so far already orders the two.
It keeps one vector clock a node, the last position of each lane the node is known to follow; a
dependency the clock already covers is dropped. Copying a clock and merging the clock of each kept
edge cost one step a lane, so a plan of N nodes and E dependencies on K lanes takes O((N + E) K).
Fewer edges mean fewer dependencies the device resolves at every replay.

## The price of a plan

`replay_price_ns()` predicts one step of a plan from the device's `ReplayCosts`. It adds two parts:

- **the step of a graph with one root and one sink:** the larger of `launch_ns`, the host's launch,
  and the device's time, which is `gap_ns` between two steps and then the makespan of the recorded
  nodes. A node continues the latest-finished of its sources that no other node continues, and starts
  right after it; it waits `edge_ns` after each of its other sources. Two nodes start at least
  `issue_ns` apart;
- **the plan's ends:** `root_ns` for each root past the first or `sink_ns` for each sink past the
  first, whichever comes to more.

Nothing in the price reads a lane number. Two plans that record the same nodes, order and edges cost
the same, whatever their lanes are called.

`with_cheapest_ends()` prices a plan with no idle kernel, with one before its roots, with one after
its sinks and with both, and keeps the cheapest; the fewest kernels win a tie. An idle kernel costs
the device one node and leaves the plan one root or one sink.

The device's step lets every ready kernel run beside the others. Kernels that each fill the device
do not, so the price of a wide plan of large kernels is too low; the race corrects the choice on the
steps themselves.

## The planners

`RuntimeSettings::replay_lanes` names the planner, from `RuntimeConfig::replay_lanes`.

- `SingleLanePlanner` puts every node on one lane in the compiled order, the chain's form.
- `EveryEdgePlanner` gives every node its own lane and keeps every dependency of the DAG and no
  idle kernel, the graph a caller of the driver's own graph interface would build.
- `CostedLanePlanner`, the default, schedules the DAG by HEFT on 1, 2, 4 and further lanes up to its
  width or `K_MOST_LANES`, 128. `LaneSchedule` takes the nodes in falling upward rank and puts each
  on the lane where it finishes first, paying `edge_ns` for a source on another lane; only the first
  empty lane is tried among the empty ones. Each lane count is priced as above, and the fewest lanes
  win a tie.
- `FixedLanePlanner` schedules the same way on the lane count `RuntimeSettings::replay_lane_count`
  gives, when that is not 0, and is priced but never compared.

A plan of width 1 takes one lane under `Costed` without a probe.

## Candidates

`lane_candidates()` returns the plans a chained plan may be recorded with. `Single` and `EveryEdge`
give their one plan, and so does a `replay_lane_count` other than 0. `Costed` gives, for a plan
wider than one node, the costed plan when it has more than one lane, the every-edge plan and the
one-lane plan, the last two with their cheapest ends, and orders them by price, the lowest first. A
plan that records the same graph as one before it is dropped. With `RuntimeSettings::replay_race`
off only the first is kept. When the costs of the device are not known, the one-lane plan leads and
the every-edge plan is raced against it. Each candidate is logged at `DEBUG` with its layout, its
edges, its lanes and its idle kernels.

## The race

`record_steps()` records the first candidate at once. With more than one, `RacedSteps` holds it and
records each other candidate at its first turn. `LaneRace` orders the turns:

1. `RacedSteps::K_LEAD`, 8, untimed submissions of the first candidate alone.
2. One untimed submission of each other candidate, which uploads its executable graph.
3. `K_ROUNDS`, 5, rounds that time one burst of each candidate, in an order drawn anew each round
   from a fixed seed. A burst is `K_BURST`, 8, submissions back to back, from a drained queue to a
   drained queue, so its time holds the overlap of one launch with the device's work on the one
   before.

A run that makes fewer than 8 submissions before it waits sets a burst of its own length, and
`before_drain`, the submissions a run has left before it waits, reaches the race through
`RecordedSteps::submit()`. A later run too short for the burst starts the rounds again with a shorter
one. The submissions a run has left after its last burst run on the first candidate, untimed. A
burst that a run ended inside of is timed again.

A candidate whose burst took more than `K_DROP_RATIO`, 1.5, times the fastest burst of its round in
`K_DROP_ROUNDS`, 2, rounds leaves the race. After the last round the candidate whose median time a
submission is lowest wins, and a tie keeps the one priced lower. The race runs on the plan's own
steps, so every submission is a step the run asked for; every candidate keeps every dependency of
the plan, so the bytes do not depend on which one ran. The queue is then drained, the losing
recordings are freed, each median is logged at `DEBUG` with the winner, and later submissions run
the winner.

`DriftWatch` times one burst of the winner after every 1024 submissions. When the median of the last
five samples has left the winning time by more than 1.25 times either way, the plan is raced again
with its winner leading. A race that keeps its winner doubles the submissions between two samples, up
to 2^20. A race whose bursts were shorter than 8 submissions is run once more by the first run long
enough for full ones.

A candidate whose recording throws leaves the race, whether the device refused a node or a task body
failed, and its turn goes to the next one. Before the decision, the race is current while every
recording it holds is current, and its refresh updates each recording that is not, so a reuse that
rebinds the plan keeps the race; when one of them offers no refresh, none is refreshed and the plan
is recorded again.

## Costs

`ProbedReplayCosts`, the runtime context's `replay_costs()`, measures the device's replay costs
once per device, under the zone `chain.probe_costs`, and keeps the answer, a failure included. It
records these shapes of a one-item kernel on a private in-order queue of the device:

| Shape | What it gives |
| --- | --- |
| One node | `launch_ns` |
| Chains of 16 and 48 | `node_ns`, their slope, and `gap_ns`, what is left of the shorter one |
| One root, 16 or 128 branches and one join | `issue_ns`, from their difference |
| One root, 16 levels of two nodes each after both of the level before, one sink | `edge_ns`, one wait a level |
| 16 roots and one join | `root_ns`, from what it takes beyond the fork and join of 16 branches |
| One root and 16 sinks | `sink_ns`, from the same difference |
| 16 kernels submitted one by one | `submit_ns` |

All are recorded and replayed twice before the first is timed. Five rounds then time each shape
once, 8 replays back to back, and a shape's time is its median over the rounds; a clock that rises
during the probe so raises every shape alike. The shapes that price a join or a branch have one root
and one sink, and the two that price a root or a sink are compared with the fork and join of as many
branches, so a term is not charged for another's work. A negative term is clamped to zero, and
`node_ns` to at least 1 ns. The graphs are freed last to first, which keeps the probe from slowing the
plans recorded after it
([measured](../../../../docs/design/GRAPH_REPLAY/ROOTS_AND_SINKS.md#the-order-the-probe-frees-its-graphs-in)).
A probe that throws is logged at `WARN` and the device keeps no costs.

`LedgerNodeCosts` gives each node the median time its previous timed runs recorded in the plan's
profiling ledger, by registration index. A node with no record takes the cost of `WaveNodeCosts`:
the probed node cost times the waves its launched width takes on the device, where a wave is the
device's compute units times its largest work-group. A node of unknown width takes one wave.
