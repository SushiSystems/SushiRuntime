# Lane race

Phase 20 of [GRAPH_REPLAY](README.md). Phase 17's cost model chooses a replayed plan's lanes from
probed device constants ([REPLAY_COST_MODEL.md](REPLAY_COST_MODEL.md)). This page covers the plans
where the model chooses wrong, and the measured race that replaces its choice with the fastest of
three recordings.

## What the model gets wrong

The first comparison of 2026-12-16 replayed W3, the wavefront, on the costed plan in 38.2 us a step
at 8 x 8 and 99.2 at 16 x 16. Raw CUDA Graph replayed the same cells in 22.4 and 57.8, and Taskflow
and Kokkos landed near it. Raw CUDA Graph adds every cell after its top and left neighbours, so its graph holds every
dependency of the plan: the graph `ReplayLanes::EveryEdge` records.

The costed planner put the 8 x 8 plan on 4 or 5 lanes, as the probe varies by process, and the
16 x 16 plan on 8. A replay of the model outside the runtime gives the same choices, predicting
39.5 us on 5 lanes and 85.4 on 8. The model
charges a node that waits on two lanes `t_join`, 3.2 to 4.6 us on the test bed, and adds `t_lane`
for every lane at launch. A wavefront cell waits on two cells, so the model prices every-edge
recordings as one join per cell and rejects them. The device does not pay that: the every-edge
recording replays W3 1.7 to 1.8 times faster than the model's choice.

The join cost cannot simply shrink. On W2 at W = 256 every edge means one join of 256 branches,
and it replays in 990.4 us against 263.5 on one lane, so the probe's `t_join` is right there. The
probe measures a fan-in of 8 branches into one node; a wavefront has 64 or 256 fan-ins of 2, which
the CUDA driver schedules differently, and no timeline of the device was available to model that
(Nsight Systems needs administrator rights on the test bed).

## The race

The runtime measures the step it is going to run many times, using the steps the run asked for.
A replay runs the user's kernels, so timing an extra replay would run them an extra time, and a
kernel that accumulates would leave other bytes. The race instead spends the plan's first steps on
the candidates in turn. Every candidate keeps every dependency of the plan, directly or through
the lane order, so any interleaving of candidates leaves the bytes one recording would.

Under `ReplayLanes::Costed` a plan wider than one node has three candidates, in this order: the
costed planner's plan, the every-edge plan and the one-lane plan. A candidate that records the
same nodes in the same order with the same edges as an earlier one is dropped. `Single` and
`EveryEdge` keep their one plan and do not race, nor does a plan one node wide.

1. The first candidate is recorded when the plan is prepared, as before, and runs the plan's first
   8 submissions alone. The others are recorded at their first turn after that, so a plan that
   lives a few steps pays for one recording.
2. Each other candidate runs one untimed submission, which uploads its executable graph.
3. Four rounds then time one submission of each candidate. A timed submission waits for the queue
   before and after it, on the engine's clock. A burst of several submissions would sometimes
   straddle the end of a run and time the caller's work between runs with it.
4. The candidate with the fastest timed submission wins; a tie keeps the earlier candidate. The
   queue is drained, the others are freed, and every later submission runs the winner.

A race of three candidates takes 22 submissions, 12 of them timed and waited for. The
comparison's harness runs 3 warm-up samples of 10 steps, so the race ends inside the warm-up of
W3. A run shorter than the race leaves it to the next run of the same plan; the race state lives
in the plan's recording, which a reuse keeps. A wide plan compiled anew for every run of more than
9 steps pays the two extra recordings at every run (B-241); the lead keeps a shorter run at one.

A timed submission measures latency, launch and device time in series, while a run of many steps
overlaps the next launch with the device's work. The two rank candidates the same way when the
device's time dominates, as on W3. A candidate that is cheap on the device and costly to launch is
ranked below where its throughput would put it.

## What the race measured

On the test bed the race's fastest timed step of each candidate was:

| Plan | Costed | Every edge | One lane | Winner |
| --- | ---: | ---: | ---: | --- |
| W3, 8 x 8 | 45.6 us (4 lanes) | 30.5 us | 79.7 us | every edge |
| W3, 16 x 16 | 107.3 us (8 lanes) | 70.3 us | 297.4 us | every edge |
| W2, W = 16 | 25.2 us (1 lane) | 59.0 us | same as costed | costed |
| W2, W = 256 | 263.5 us (1 lane) | 990.4 us | same as costed | costed |

A timed step includes the waits around it, so it runs longer than a step of `run(steps)`. With the
race, the second comparison of 2026-12-16 replays W3 in `run(steps)` in 22.6 us at 8 x 8 and
56.1 at 16 x 16, against raw CUDA Graph's 23.7 and 57.4 and Taskflow's 21.9 and 57.3; the first
comparison of the day, on the costed plan alone, took 38.2 and 99.2. In `run(1)` the replay
matches raw CUDA Graph at 16 x 16 and runs 6% above it at 8 x 8, 29.1 against 27.5 us, which is the
per-run host cost of `run(1)` (B-242). W2 keeps its one-lane plan, 257.4 us at W = 256, and every
other replay row stays within the run-to-run spread. The wide replay test with kernels that
accumulate, `AWideGraphOnCostedLanesLeavesTheBytesOfTheChain`, races on its first run and leaves
the chain's bytes after each of three runs.

## What a reuse does mid-race

`RecordedSteps::is_current()` of the race holds while every recording it made is current. Before
the decision, the race's refresh updates each recording that is not current, as phase 19 updates a
single one, so a reuse that rebinds the plan keeps the race where it was. When one of them offers
no refresh, none is refreshed, and the plan is recorded again and races from the start. After the
decision the race offers the winner's refresh. A candidate recorded after the rebinding records
the nodes as they are then.

## Where it lives

`LaneRace` (`modules/engine/execution/include/SushiRuntime/execution/lane_race.hpp`) orders the
turns and keeps each candidate's fastest time; it touches no device, so small tests cover it.
`RacedSteps` (`raced_steps.hpp`) is a `RecordedSteps` that holds the candidates' recordings and
runs the turns. `lane_candidates()` (`source/lane_candidates.cpp`) builds the candidate list from
`RuntimeSettings::replay_lanes`, and `record_steps()` in `source/chain_replay.cpp` records the first
candidate and wraps the rest. Each candidate's time and the winner are logged at `DEBUG` in the
execution module's category, which `SR_LOG_LEVEL=execution=debug` shows.
