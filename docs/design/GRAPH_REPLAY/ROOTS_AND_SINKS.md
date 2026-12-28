# Roots and sinks

Phase 21 of [GRAPH_REPLAY](README.md). This page holds what one launch of a recorded graph costs,
the price a plan gets from it, and the two idle kernels that take most of the cost away. Every
number is from the RTX 3080 Ti test bed: Windows 10 under WDDM, driver 621.47, CUDA 12.6.

## What a launch pays for

Phase 17 charged a plan for its lanes and for the lanes each join waits on. A raw CUDA program then
timed one-thread kernels in shapes that vary one thing at a time, ten processes a shape, launches
back to back. The median microseconds of one launch:

| Shape | N = 1 | N = 8 | N = 64 | N = 256 |
| --- | ---: | ---: | ---: | ---: |
| N roots, no edge | 4.6 | 37.3 | 250 | 985 |
| N roots into one join | | | 253 | 998 |
| One root into N sinks | | 12.1 | 50.3 | 183 |
| One root, N branches, one join | | 7.9 | 15.7 | 44.4 |
| A chain of N | 4.5 | | 58.3 | 228 |

- **Each root past the first adds about 4 us.** `cudaGraphLaunch` itself takes that long:
  submitting the graph of 256 roots keeps the calling thread busy for all of its 985 us.
- **Each sink past the first adds about 0.6 us**, unless the graph has as many roots: 256 loose
  nodes cost no more than 256 roots that meet in one join. The calling thread is busy for 160 of the
  183 us of the fork.
- **A join's in-degree costs next to nothing.** The join of 256 branches adds 13 us to 256 roots,
  and behind one root the whole fan-out and its join take 44.4 us, a fifth of a chain of as many
  nodes.
- **The order nodes are added in, and edges that cross, change no median** by more than its spread.
- **An empty node is no root.** One empty node before 64 roots leaves the launch at 249.5 us, since
  the driver drops it and launches the 64 as before.

NVIDIA states the first of these without measuring it: "the impact is expected to be linear with
the number of root nodes" (the blog post in the literature table of the [topic page](README.md)).

## Idle kernels

An empty node does not help, but a kernel does. One kernel of one thread that does nothing, before
every root, leaves the graph one root; one more after every sink leaves it one sink. The 256 roots
then launch and run in 44.0 us, and the host is busy for 3.0. The kernels cost the device one node
each, 0.7 us.

`record_idle_kernel()` records such a kernel. It names no operand and writes nothing, so it changes
no byte a step leaves. In a launch of several steps the first one stands before the roots of the
first copy and the last one after the sinks of the last copy. Between two copies every root of the
later one follows every sink of the earlier one, with no node of the runtime's own.

`ReplayLanes::EveryEdge` never adds one. It records what a caller of the driver's graph interface
would, and is the baseline the other layouts are measured against.

## The connections of a graph with several roots

The driver maps the streams of a process onto a few hardware queues, 8 unless
`CUDA_DEVICE_MAX_CONNECTIONS` says otherwise. A graph with several roots runs at most that many
kernels side by side; behind one idle kernel the number changes nothing. A join of 256 kernels of 20
us, each on one of the device's 80 processors, in median microseconds a launch over ten processes,
by the number of connections:

| Recording | 1 | 2 | 4 | 8 | 16 | 32 | Behind one idle kernel |
| --- | ---: | ---: | ---: | ---: | ---: | ---: | ---: |
| 8 lanes | 4751 | 2644 | 1431 | 766 | 764 | 766 | 705 to 711 |
| 16 lanes | 4767 | 2672 | 1445 | 781 | 482 | 483 | 368 |
| 32 lanes | 4838 | 2673 | 1482 | 827 | 498 | 309 | 202 |
| 64 lanes | 4894 | 2715 | 1525 | 946 | 480 | 385 | 121 |
| Every edge | 5438 | 3046 | 1844 | 1393 | 1266 | 1328 | 111 |

The last column holds at every number of connections. So the idle kernel is worth more than the
launch of the roots it replaces: 32 lanes gain 625 us from it at 8 connections, of which the 31
further roots explain 119.

## The price of a plan

```
step = max(launch, gap + makespan) + max(root * (roots - 1), sink * (sinks - 1))
```

The first term is a graph with one root and one sink: the host's launch or the device's work,
whichever is longer. `makespan` walks the recorded nodes over time. A node starts right behind the
source it continues, and `edge` later when it waits for a source another node already continues; two
nodes start at least `issue` apart, which is what the device's front end takes to launch one kernel.
The second term is the plan's further roots or its further sinks, whichever cost more.

The price reads the graph that is recorded and no lane number, so two assignments that give one
graph have one price. Under phase 17 they did not: a plan paid for the lanes it named.

Fitted to 213 recordings of the raw CUDA program, the seven terms are, in microseconds:

| Term | Value | 95% interval | Median error without it |
| --- | ---: | ---: | ---: |
| `launch` | 5.06 | 4.88 to 5.25 | 3.5% |
| `root` | 3.84 | 3.80 to 3.90 | 5.6% |
| `sink` | 0.58 | 0.57 to 0.59 | 5.8% |
| `gap` | 3.33 | 3.14 to 3.65 | 5.5% |
| `node` | 0.72 | 0.67 to 0.76 | 4.0% |
| `edge` | 0.56 | 0.39 to 0.64 | 2.7% |
| `issue` | 0.149 | 0.147 to 0.151 | 9.5% |

With all seven the price misses a recording's measured time by 3.1% in the median and 16.9% at the
ninetieth percentile. The edge does not earn its place there, since few of those shapes wait for
one. It does on the 225 recordings of a join, a wavefront and a tiled Cholesky factorization with
kernels of 1 to 20 us, which the fit never saw: the plan the price picks among those of one graph
takes at most 1.2% longer than the fastest one, and 8.8% longer when edges are free. On those
recordings the price misses the measured time by 11.5% in the median.

`with_cheapest_ends()` prices a plan with no idle kernel, with one at either end and with both, and
keeps the cheapest. On a device whose roots cost nothing none is added.

### Why the ends stand outside the larger of the two

The first form of the price put roots and sinks into the host's launch, so a step whose kernels ran
longer than its launch paid nothing for them. The runtime then chose 8 lanes and no idle kernel for
256 kernels that meet in one join, priced at 39 us and measured at 87, where 16 lanes behind an idle
kernel take 48. On the raw CUDA recordings the first form missed the measured time by 32.9% at the
ninetieth percentile, against 16.9% for the one above.

## The probe

`ProbedReplayCosts` replays shapes that share their roots and sinks wherever a join or a branch is
priced, and share their joins wherever a root or a sink is. Phase 17's probe did not. It took a
join's cost from 8 chains that end in one node, less the same 8 chains that start from one. The
first graph has 8 roots and the second 1, so the 3.2 to 4.6 us it called the cost of a join were
seven launches of a root, spread over seven branches.

The shapes are timed in turn, five rounds of one burst each, and every term comes from their
medians. Timed one shape after the other, two probes priced one plan up to 36.1% apart, since the
device raises its clock while a probe runs; in rounds they differ by at most 2.7%. The shapes and
what each gives are in
[lane_planning.md](../../../modules/engine/execution/source/lane_planning.md#costs).

### The order the probe frees its graphs in

A probe that frees its eight graphs in the order it recorded them slows every launch after it. The
table gives microseconds a step of W3 at 8 by 8, recorded with every edge, by what the process did
before it recorded the wavefront: medians of 16 processes, taken in random order in two sessions.

| Before the wavefront | `run(steps)` | `run(1)` |
| --- | ---: | ---: |
| Nothing | 22.52, 22.43 | 28.74, 28.66 |
| The whole probe, graphs freed first to last | 23.02 | 29.23 |
| The graphs recorded, never launched, freed first to last | 23.11 | 29.26 |
| The graphs recorded and kept | 22.58 | 28.99 |
| Each graph freed before the next was recorded | 22.52 | 28.73 |
| The graphs recorded, never launched, freed last to first | 22.32 | 28.74 |
| The whole probe, graphs freed last to first | 22.31 | 28.77 |

So the order of the frees costs 0.5 to 0.6 us a launch, and the probe's launches cost nothing. The
probe frees its graphs last to first. What the driver does with the order is not known, and Linux
has no measurement. A race frees the recordings of its losers and a recompiled plan its own, and what
that costs the plans recorded after them is not measured either.

## What the price leaves out

- **Kernels that fill the device.** The walk lets every ready kernel run beside the others. Two that
  each need every compute unit run in turn, so the price of a wide plan of large kernels is too low.
  The [race](LANE_RACE.md) corrects the choice.
- **The connections of a graph with several roots**, above. The price of such a plan without an
  opening idle kernel is too low when its kernels are long.
- **Many short kernels that each wait for several others.** A tiled Cholesky factorization of 364
  kernels of no length takes 100 us and is priced at 64. A cost for every awaited source would close
  that gap and open one of the same size on a wavefront, so no term was added.
- **Two or four roots.** Launched back to back they take 14 to 25 us more than the law says, 24.3 us
  for two and 10.0 when each launch is waited for. No term explains it. An opening idle kernel
  removes it: 5.9 us.
- **Other systems.** Linux, AMD and Intel devices have no measurement. The probe reads the device it
  runs on, so a system with other costs gets other prices, but no run has shown it.

## Where it lives

`ReplayCosts` holds the terms. `replay_price_ns()` and `with_cheapest_ends()`
(`modules/engine/execution/include/SushiRuntime/execution/replay_price.hpp`) price a `LanePlan`,
whose `opens_idle` and `closes_idle` say which idle kernels it records; no function of the two
touches a device. `CostedLanePlanner` compares lane counts by that price, and `lane_candidates()`
orders the race's candidates by it.

## Set aside

- **An empty node before the roots.** Measured, and no cheaper.
- **Chaining the roots.** One edge from each root to the next also leaves one root, but 256 kernels
  in a row take the 228 us of a chain, five times what they take behind an idle kernel.
- **Idle kernels under `EveryEdge`.** They would make the baseline another layout.
