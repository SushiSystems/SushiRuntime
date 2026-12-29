# Lane race

Phases 20 and 22 of [GRAPH_REPLAY](README.md). The cost model chooses a replayed plan's layout from
probed device costs ([ROOTS_AND_SINKS.md](ROOTS_AND_SINKS.md)). This page covers why the choice is
still checked on the plan's own steps, how, and when it is checked again.

## Why a race stays

Phase 20 built the race to correct phase 17's model, which rejected the every-edge recording of a
wavefront. The model charged every cell that waits on two lanes 3.2 to 4.6 us. That was no cost of
a join. The probe had compared a graph of 8 roots with a graph of 1, so its join term held the
launch cost of seven roots, and a wavefront has one root whatever its joins are. Phase 21 prices
roots, sinks and edges apart.

A price can still be wrong for reasons no probe of one-item kernels can see:

- kernels that each fill the device run in turn, and the price lets them overlap;
- a driver changes a cost the probe measured, or one the model has no term for;
- another process holds part of the device.

So the race checks a price and does not replace it.

## The race

The runtime measures the step it is going to run many times, using the steps the run asked for.
A replay runs the user's kernels, so timing an extra replay would run them an extra time, and a
kernel that accumulates would leave other bytes. The race instead spends the plan's own steps on
the candidates in turn. Every candidate keeps every dependency of the plan, directly or through
the lane order, so any interleaving of candidates leaves the bytes one recording would.

Under `ReplayLanes::Costed` a plan wider than one node has up to three candidates: the costed
planner's plan when it has more than one lane, the every-edge plan and the one-lane plan. Each
carries the idle kernels that make it cheapest, and the lowest price goes first. A candidate that
records the same graph as an earlier one is dropped.

1. The first candidate is recorded when the plan is prepared and runs the first 8 submissions alone.
   The others are recorded at their first turn after that, so a plan that lives a few steps pays for
   one recording.
2. Each other candidate runs one untimed submission, which uploads its executable graph.
3. Five rounds each time one burst of 8 back-to-back submissions per candidate. The queue is drained
   before and after a burst. The order of the candidates is drawn anew every round.
4. A candidate more than 1.5 times slower than its round's fastest in two rounds leaves the race.
5. The candidate with the lowest median wins, and a tie keeps the one priced lower. The queue is
   drained, the others are freed, and later submissions run the winner.

A race of three candidates takes at most 130 submissions of one long run. What a shorter run has left
after its last whole burst is not timed and comes on top.

### What phase 22 changed, and why

- **Bursts.** Phase 20 timed one submission between two waits, which is latency: the launch and the
  device's work in series. A run of many steps overlaps one launch with the work of the one before,
  so a layout that is cheap on the device and dear to launch was ranked too low. A burst measures
  the throughput the run gets.
- **A random order.** With a fixed order the same candidate always runs first after the lead, when
  the clocks may still be rising. Mytkowicz et al. show that a setup held constant biases a
  comparison, and draw the setup at random against it.
- **The median of five.** Phase 20 kept the fastest of four, which rewards a layout that is fast
  once. Five samples are too few for a confidence interval that assumes no distribution, which takes
  more than five (Hoefler and Belli); the race ranks and states no interval.
- **An early exit.** One layout can take 20 times as long as another. Dropping the worst and giving
  the rest the steps, as successive halving does, bounds what the run pays for finding out.

### Runs shorter than a burst

`RecordedSteps::submit()` is told how many submissions the run has left before it waits. A run that
makes fewer than 8 sets a burst of its own length, a longer one keeps 8, and submissions left over
after a run's last whole burst run on the leader, untimed. A burst a run ended inside of is timed
again, so no sample holds the caller's work between two runs. A graph stepped by `run(1)` is raced
on single steps, which is what it runs.

## Drift

A winner is timed again. `DriftWatch` takes one burst of it after every 1024 submissions, and when
the median of the last five has left the winning time by more than 1.25 times, up or down, the plan
is raced again with the winner leading. A race that confirms its winner doubles the distance to the
next sample, up to 2^20 submissions; one that changes it starts at 1024 again. STAR-MPI widens the
window it watches a collective operation in the same way while its choice holds.

A race decided on bursts shorter than 8 is run once more by the first run long enough for full ones,
since single steps rank the layouts by latency.

## What the race costs

| Part | Submissions |
| --- | --- |
| Lead | 8, on the plan the price put first |
| Upload | 1 for each other candidate |
| Rounds | 5 bursts of 8 for each candidate still in the race |
| Watch | 8 in every 1032 at first, 8 in every 1,048,584 at most |

Only the bursts of a candidate that loses are slower than they would have been. The recordings of
the losers cost what any recording costs, and are freed when the race ends.

## What a reuse does mid-race

`RecordedSteps::is_current()` of the race holds while every recording it made is current. Before
the decision, the race's refresh updates each recording that is not current, as phase 19 updates a
single one, so a reuse that rebinds the plan keeps the race where it was. When one of them offers
no refresh, none is refreshed, and the plan is recorded again and races from the start. After the
decision the race offers the winner's refresh. A candidate recorded after the rebinding records
the nodes as they are then.

## Switches

`RuntimeConfig::replay_race = false` records the plan priced lowest and never races, which is the
model alone. `RuntimeConfig::replay_lane_count` records one lane count. `RunReport::replay` states
the layout that ran, its predicted step and, once a race has ended, its measured one, so a run shows
how far the price was off.

## Where it lives

`LaneRace` (`modules/engine/execution/include/SushiRuntime/execution/lane_race.hpp`) orders the
turns and keeps each candidate's samples, and `DriftWatch` (`drift_watch.hpp`) says when to race
again; neither touches a device, so small tests cover both. `RacedSteps` (`raced_steps.hpp`) is a
`RecordedSteps` that holds the candidates' recordings and runs the turns. `lane_candidates()`
(`source/lane_candidates.cpp`) builds the candidate list from the runtime settings, and
`record_steps()` in `source/chain_replay.cpp` records the first candidate and wraps the rest. Each
candidate's median and the winner are logged at `DEBUG` in the execution module's category, which
`SR_LOG_LEVEL=execution=debug` shows.
