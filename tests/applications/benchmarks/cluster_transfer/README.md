# cluster_transfer tests

The tests of the scenario benchmark `applications/benchmarks/cluster_transfer/`. With
`SR_BUILD_BENCHMARKS` and `SR_ENABLE_DISTRIBUTED` on, `CMakeLists.txt` builds them, with the units of the
benchmark's master, into `sr_cluster_transfer_tests`. No test opens a socket.

| Test | What it proves |
| --- | --- |
| `Small_ClusterTransferOptions.NoOptionMeasuresTheDefaultSizesOnLoopback` | An empty command line listens on `127.0.0.1:5555` and measures 4, 64 and 256 MiB with 15 samples after 3 untimed ones. |
| `Small_ClusterTransferOptions.EachOptionStoresItsValue` | Every option reaches its field. |
| `Small_ClusterTransferRefusal.ARefusedCommandLineNamesTheOption` | One row per refused command line; the message names the option. |
| `Medium_ClusterTransferSheet.TheFileHoldsEachLineOfTheReport` | The file holds the notes and the figures in order. |
| `Medium_ClusterTransferSheet.AFileThatCannotBeWrittenIsReported`, `Small_ClusterTransferSheet.AReportWithoutAFileIsComplete` | A report is complete when every line reached its file, or it has none. |
| `Small_ClusterTransferKernel.AnElementOfTheOutputIsTheInputsPlusOne` | The kernel writes its own element, one more than the input's, and no other. |
| `Medium_ClusterTransferCase.ANewInputTravelsForEachSample` | With a new input the worker pulls it for every sample, and each timed sample has a time. |
| `Medium_ClusterTransferCase.AKeptInputTravelsOnce` | With a kept input the worker pulls it once. |
| `Medium_ClusterTransferCase.ATaskTheMasterRanItselfFailsTheCase` | With no worker registered the case ends with a failure and no result. |

`Medium_ClusterTransferCase` runs the master and a real worker in one process over `InProcessTransport`.
