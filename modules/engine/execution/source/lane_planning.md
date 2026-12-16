# lane_planning

**Describes:** `modules/engine/execution/include/SushiRuntime/execution/chain_dag.hpp`, `modules/engine/execution/include/SushiRuntime/execution/lane_plan.hpp`, `modules/engine/execution/include/SushiRuntime/execution/lane_planner.hpp`, `modules/engine/execution/include/SushiRuntime/execution/costed_lane_planner.hpp`, `modules/engine/execution/include/SushiRuntime/execution/replay_costs.hpp`, `modules/engine/execution/source/probed_replay_costs.cpp`, `modules/engine/execution/source/ledger_node_costs.cpp`, `modules/engine/execution/source/wave_node_costs.cpp`, `modules/engine/execution/source/lane_candidates.cpp`, `modules/engine/execution/include/SushiRuntime/execution/lane_race.hpp`, `modules/engine/execution/include/SushiRuntime/execution/raced_steps.hpp`

How a replayed plan's nodes are laid out on lanes before `ExplicitRecordedGraph` records them
([the replay's page](chain_replay.md)). The cost model and its terms are in
`docs/design/GRAPH_REPLAY/REPLAY_COST_MODEL.md`, phase 17. The [module README](../README.md) links
this page.

## ChainDag

`ChainDag::of()` turns a chained plan's compiled order into dependencies by position: a node's
successor becomes an edge when it comes later in the order. A successor earlier in the order orders
one step after the one before it, which the submissions already order, so it is left out. `width()` is the most nodes that share one depth of the longest path from a root,
which bounds the lanes a planner can use.

## LanePlan and plan_on_lanes

A `LanePlan` gives each node a lane, the order nodes are recorded in and, for each node, the sources
of the edges recorded into it. `plan_on_lanes()` builds it from a lane assignment: each node
depends on the node before it on its lane, and on a predecessor on another lane only when nothing
kept so far already orders the two. It keeps one vector clock a node, the last position of each
lane the node is known to follow; a dependency the clock already covers is dropped. Fewer edges mean
fewer dependencies the device resolves at every replay.

## The planners

`RuntimeSettings::replay_lanes` names the planner, from `RuntimeConfig::replay_lanes`.

- `SingleLanePlanner` puts every node on one lane in the compiled order, the chain's form.
- `EveryEdgePlanner` gives every node its own lane and keeps every dependency of the DAG, which a
  comparison uses to see what the pruning saves.
- `CostedLanePlanner`, the default, schedules the DAG by HEFT on 1, 2, 4 and further lanes up to its
  width. Nodes are taken in falling upward rank. A node goes on the lane where it finishes first,
  paying `edge_ns` for each source on another lane and `join_ns` for each source past the first such
  one, and only the first empty lane is tried among the empty ones. The predicted time of a lane
  count is the larger of the launch floor `launch_ns` and the schedule's makespan plus `lane_ns` a
  lane. The fewest lanes win a tie, since a lane costs the device a stream.

A plan of width 1 takes one lane under `Costed` without a probe. When the costs of the device are not
known, the costed planner gives one lane.

## Candidates and the race

`lane_candidates()` returns the plans a chained plan may be recorded with, in the order they are
tried. `Single` and `EveryEdge` give their one plan. `Costed` gives, for a plan wider than one node,
the costed planner's plan, the every-edge plan and the one-lane plan, and drops a plan that adds the
same nodes in the same order with the same edges as one before it. Each is logged at `DEBUG` with
its edge and lane counts.

`record_steps()` records the first candidate at once. With more than one, `RacedSteps` holds it and
records each other candidate at its first turn. `LaneRace` orders the turns: `K_LEAD_TURNS`, 8,
untimed submissions of the first candidate alone, one untimed submission of each other candidate,
then `K_TIMED_ROUNDS`, 4, rounds of one timed submission each, in candidate order.
A timed submission waits for the queue before and after it, so its time is its own. The candidate
whose fastest timed submission is fastest wins, and a tie keeps the earlier one, the costed plan
first. The race runs on the plan's own steps, so every submission is a step the run asked for;
every candidate keeps every dependency of the plan, so the bytes do not depend on which one ran.
A race of three candidates takes 22 submissions.

Once the race is decided, the queue is drained, the losing recordings are freed, each candidate's
fastest time is logged at `DEBUG` with the winner, and every later submission runs the winner.
A candidate whose recording throws a `sycl::exception` leaves the race, and its turn goes to the
next one. Before the decision, the race is current while every recording it holds is current, and
its refresh updates each recording that is not, so a reuse that rebinds the plan keeps the race;
when one of them offers no refresh, none is refreshed and the plan is recorded again.
`docs/design/GRAPH_REPLAY/LANE_RACE.md` holds the reasoning.

## Costs

`ProbedReplayCosts`, the runtime context's `replay_costs()`, measures the device's replay costs
once per device, under the zone `chain.probe_costs`, and keeps the answer, a failure included. It
records six shapes of a one-item kernel on a private in-order queue of the device: one node, chains
of 16 and 48, one root followed by 8 chains of 6, the same 8 chains followed by one join, and 16
levels of two nodes, each after both nodes of the level before.
Each is replayed twice to warm, then 5 samples of 8 back-to-back replays each are timed, and the
median is used. The terms come out of the differences: the node cost is the slope between the two
chains, the edge and lane costs solve the fan-out and lattice pair, the join cost is the fan-in over
the fan-out per branch, and the launch floor is the single node. A negative term is clamped to zero.
A probe that throws is logged at `WARN` and the device keeps no costs.

`LedgerNodeCosts` gives each node the median time its previous timed runs recorded in the plan's
profiling ledger, by registration index. A node with no record takes the cost of `WaveNodeCosts`:
the probed node cost times the waves its launched width takes on the device, where a wave is the
device's compute units times its largest work-group. A node of unknown width takes one wave.
