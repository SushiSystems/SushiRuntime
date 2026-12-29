# sushiruntime tests

The runners and sessions here drive a runtime on the CPU device alone, through
`RowSetup::device` and the device kind `GraphSession` takes.

## test_chain_recording.cpp

The file checks that one step of a recorded chain of four nodes leaves four in the last counter, and
that one step of a handed chain adds each value the host gave.

## test_graph_session.cpp

| Test | What it proves |
| --- | --- |
| `AFilledBufferReadsBackItsValues` | A buffer filled from the host reads back the same values. |
| `AChainedRunStatesNoRecording` | A run on the chain names no layout and no steps per launch. |
| `TheFirstFailureIsKept` | A second failure does not replace the first, and a failed session is not ready. |

## test_runtime_path.cpp

The file checks that the rows run the scheduler, the chain and the replay, in that order.

## test_sushiruntime_catalog.cpp

The file checks that one chain size gives every layer both call shapes, one rebuild size gives
every layer a reuse, an update and a rebuild row and the replay a record and a handed row, and
`--layout all` gives the replay of a wavefront a row per layout with the launch nodes asked for.

## test_workload_runners.cpp

| Test | What it proves |
| --- | --- |
| `EachSteppedWorkloadMatchesItsOracle` | The chain, fan-out, wavefront and pipeline runners leave their oracle after two samples on the chain layer. |
| `TheChainMatchesItsOracleOnTheOtherLayers` | The chain runner leaves its oracle on the scheduler and on the replay. |
| `EachRebuildVariantMatchesItsOracle` | The reuse, update and rebuild runners leave the chain's oracle. |
| `TheHandedVariantMatchesItsOracle` | The handed runner leaves the chain's oracle on the replay while its values change. |
