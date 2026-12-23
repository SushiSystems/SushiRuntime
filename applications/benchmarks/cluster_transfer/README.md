# cluster_transfer

The benchmark times the round trip of one task between a master and one worker: over loopback, or
between two machines, which is what it is for. The task has one input and one output of the same
size, and its kernel writes each input element plus one.

| Program | Runs on | Holds |
| --- | --- | --- |
| `sr_cluster_transfer` | The master | The command line, the samples and the report |
| `sr_cluster_transfer_worker` | The worker | The kernel behind `run_worker()`, with the worker's own flags |

Both are in a tree built with `sr build --type release --distributed`.

## Run it

On two machines, with the same secret file on both. Write the master's address in place of
`192.168.1.10`, and let TCP port 5555 through the master's firewall:

```bash
# On the master.
sr bench cluster_transfer --distributed -- --listen 0.0.0.0:5555 --secret-file cluster.key --results two_machines.txt

# On the worker, before or after.
sr run sr_cluster_transfer_worker --distributed --type release -- --master 192.168.1.10:5555 --secret-file cluster.key
```

Any 32 random bytes make a secret file; the [guide](../../../docs/guides/DISTRIBUTED_GUIDE.md) says how to
write one. On one machine leave `--listen` and `--secret-file` out and give the worker
`--master 127.0.0.1:5555`. The master ends after its last case. The worker then waits for the next
master, or exits with code 5 when it was started with `--no-reconnect`.

| Option of the master | Default | Meaning |
| --- | --- | --- |
| `--listen HOST:PORT` | `127.0.0.1:5555` | Where the worker connects |
| `--secret-file FILE` | none | The cluster's secret; required for an address other than loopback |
| `--wait-s N` | 120 | Seconds the worker may take to register |
| `--mib LIST` | `4,64,256` | Buffer sizes in MiB, separated by commas |
| `--memory device\|shared` | `device` | Where the master's two buffers live |
| `--samples N` | 15 | Timed samples of each case |
| `--warmup N` | 3 | Untimed samples before them |
| `--results FILE` | none | A file the report is also written to |

## What is timed

A sample is one `Graph::run()` of a graph that was compiled before: the dispatch, the worker's pull of
the input, the kernel, the output's way back into the master's buffer, and the result. Before each
sample of `both_ways` a kernel on the master's device writes a new input, and after every sample the
output is compared with the expected values. Both are outside the clock.

| Case | Moves |
| --- | --- |
| `latency` | One float back. The worker holds the input already, so this is the price of a task beside its bytes. |
| `<N>MiB.both_ways` | A new input to the worker and the output back: twice N MiB. |
| `<N>MiB.output` | The output alone, because the input did not change since the worker pulled it. |

A sample that the master ran itself, or that wrote a wrong output, leaves its case without a figure, and
the program exits with 1.

## The report

Lines that start with `#` hold the version, the build, both machines with their devices, whether the frames
were sealed, where the buffers were and the number of samples. Every other line is
`<name> <value> <unit>`:

```
64MiB.both_ways.median 212.4 ms
64MiB.both_ways.lower_quartile 210.9 ms
64MiB.both_ways.upper_quartile 215.0 ms
64MiB.both_ways.rate 602.6 MiB/s
```

The values above show the form and are no result. `rate` is the bytes of the case divided by the median;
`latency` has none.
The host names of both machines are in the report, so read it before you publish it.

Tests: [`tests/applications/benchmarks/cluster_transfer/`](../../../tests/applications/benchmarks/cluster_transfer/README.md).
