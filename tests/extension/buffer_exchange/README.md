# buffer_exchange tests

The tests of the `buffer_exchange` module, mirroring `modules/extension/buffer_exchange/`.
`tests/extension/buffer_exchange/CMakeLists.txt` builds them into `sr_buffer_exchange_test_objects`, linked into `sr_extension_tests`. `sr
test` runs them with the rest; `sr run sr_extension_tests -- --gtest_filter='<pattern>'` runs
one program alone.

A section is named after a test file or folder, and a subsection after the test, helper or topic it
describes.

## test_buffer_exchange/

The tests drive `BufferExchange` over a `SharedBuffers` with no socket, so every test but the two of
`Medium_TaskEnd` is small. A `SharedBufferRig` places the buffers and a `FakeInstanceMemory` makes the
copies; it counts them, and refuses or holds one when a test asks for it. A pull is read the way a
peer's writer reads it: one `OutboundFrame`, reused for every `next()`. A chunk holds 4 KiB. An exchange
joins chunks into copies of 4 MiB, more than any buffer here holds; a test that needs a copy for each
chunk builds its exchange with `blocks_of(0)`.

`exchange_fixtures.hpp` holds what the files share: byte patterns with a guard byte behind the last
one, the transfers of a whole task and of a part, and functions that drain a pull, check an abort and
build an output chunk.

### `Small_BufferExchangeBoundary`

Runs each test at 0, 1, chunk - 1, chunk, chunk + 1 and 3 chunks + 7 bytes.

| Test | What it proves |
| --- | --- |
| `ChunkedRoundTrip` | A pulled buffer decodes frame by frame with the right prefix fields and offsets, and reassembles to the source. The same chunks sent back as task-output chunks fill a second buffer equal to the source, guard byte included. `finish_task` answers true once and false the second time. |
| `EveryStreamEndsWithALastChunk` | Only the final frame carries the last-chunk flag and only it comes back as `FinalFrame`. A 0-byte buffer is one empty chunk with the flag. |
| `ACallAfterTheFinalFrameFinishesAndLeavesTheFrameAlone` | The call after the final frame returns `Finished` and leaves the frame's payload as it was. |

### Output fence

Pins the second half of the output fence (finding DIST-03).

| Test | What it proves |
| --- | --- |
| `Small_BufferExchangeForgedVersion.ChunkIsStaleAndWritesNothing` | A chunk one version above the one its task writes, and one a version below, are each `Stale` and change no byte. |
| `Regression_AnOutputLandsThoughANeighbourRaisedTheVersion` | After the first chunk the buffer's version is raised, as the end of a node that writes another window of it does. The second chunk completes the output and the task ends whole. |
| `Small_BufferExchangeMalformedChunk.IsRefusedBeforeAnyWrite` | A chunk with the pull-reply purpose, one for a buffer the task does not write, one that declares a size other than the buffer's, one that runs past the end, and one flagged last before the end are each `Malformed`. The buffer keeps its bytes. |

### Transfer progress

| Test | What it proves |
| --- | --- |
| `ATaskNamingABufferWithNoInstanceIsNotOpened` | `open_task` refuses a task whose input, or whose output, has no instance, and leaves nothing open. |
| `AGapRefusesTheMissingPieceAndTheOneAfterIt` | After piece 0, piece 2 is a `Gap`. Piece 1, which was the expected one, is then a `Gap` too: the transfer's progress is gone. |
| `ATransferRestartsFromPieceZeroAfterAGap` | A transfer that starts again at offset 0 runs to `Completed`, and the buffer equals the payload. |
| `ADuplicateChunkDiscardsTheTransfer` | Piece 1 sent twice is a `Gap` the second time, and piece 2 after it is refused as well. |
| `AnOutputStartsOverAfterAChunkTheDeviceRefused` | A chunk the device refuses is `Failed`; the same chunk again is a `Gap`, and the output completes from piece 0. |
| `AChunkFromAnotherConnectionIsRefusedAndTheOutputGoesOn` | A chunk from a connection the task does not run on is `Unexpected`, and the task's own next chunk completes the output. |

### `Small_CopyBlocks`

A buffer of five chunks and an exchange whose blocks hold two.

| Test | What it proves |
| --- | --- |
| `APullMakesOneCopyForEachBlock` | The five chunks of a pull carry the buffer's bytes and cost three copies. |
| `AnOutputMakesOneCopyForEachBlock` | The five chunks of an output cost three copies, and the buffer holds every byte once the last chunk is taken. |
| `ABlockThatIsNoMultipleOfAChunkMovesTheSameBytes` | With blocks of two and a half chunks a pull and an output still move the same bytes. |
| `WithNoMemoryForABlockEachChunkIsCopiedAlone` | While another stream holds the one block the limits allow, a pull costs a copy for each chunk and carries the same bytes. |
| `AStreamThatEndsGivesItsBlockBack` | A second pull after the first one has its block again. |
| `ATaskTakenBackGivesTheBlockOfItsOutputBack` | So does a pull after `forget_task` ended a half-sent output. |
| `AStreamWhoseTaskEndedSendsNothingMoreOfItsBlock` | After `forget_task` the next frame is `BUFFER_ABORT`, although the block holds another chunk. |
| `ABlockTheDeviceRefusesStartsTheOutputOver` | The chunk that finds the block full reports the refused copy as `Failed`, the one after it is a `Gap`, and the output completes from piece 0. |
| `ATransferThatStartsAgainDropsTheBytesOfItsBlock` | Piece 0 sent again starts the output over, and nothing of the first attempt reaches the buffer. |
| `EachRunOfAPartIsCopiedAlone` | A part over two runs of two chunks costs two copies and leaves the chunk between them. |

### Aborted pulls

| Test | What it proves |
| --- | --- |
| `ReleasingABufferDuringAStreamAbortsItWithGone` | Finding N1. The buffer is unshared and its allocation freed between two copies of a stream. The stream's next frame is `BUFFER_ABORT` with reason `Gone`, and it is the last. `SharedBuffers` copied nothing for it, so an ASan run reports no read of the freed allocation; without ASan the test only proves the abort. |
| `ACopyTheDeviceRefusesDuringAStreamAbortsItWithGone` | A copy the device refuses ends the stream with `Gone`, and no chunk is counted. |
| `Regression_AStreamGoesOnThoughANeighbourRaisedTheVersion` | The buffer's version is raised between two `next()` calls, and the stream still ends with the buffer's last chunk. |
| `Regression_APullOfAVersionTheBufferLeftIsServedToATaskInFlight` | A pull that names the version a task was sent with gets every byte, although the buffer is already at the next one. |
| `Small_BufferExchangeUnreadPull.IsRefusedWithGone` | A pull of a buffer the task only writes, of a version no task reads, and from a worker that runs no reader each get one `BUFFER_ABORT` frame. |

### `Small_PartTransfers`

Parts of split nodes over a 64-byte buffer, which send back only the runs they write.

| Test | What it proves |
| --- | --- |
| `ARemotePartsOutputLeavesTheLocalPartsBandsUntouched` | A part over two 8-byte runs 32 apart completes with its two chunks, and every byte outside the runs keeps the local parts' value. |
| `TwoRemotePartsOnOneOutputBothLand` | Two parts on the two halves of one output, their chunks interleaved, both complete and both halves hold their bytes. |
| `AChunkOutsideTheRunsIsRefusedAndWritesNothing` | A chunk that starts in a run and goes past its end is `Malformed`, writes nothing and is not counted. |
| `AChunkInsideTheRunsButOutOfOrderIsAGap` | The second run's chunk sent first is a `Gap` and writes nothing. |
| `APartWithARunMissingIsNotWhole` | With the second run never sent, `finish_task` answers `Incomplete`. |
| `APartThatWritesNothingIsWholeAtOnce` | A part with no run finishes whole without a chunk. |
| `Regression_APartWhoseBytesTheDeviceRefusedIsNotWhole` | With its last chunk refused by the device, `finish_task` answers `Incomplete`. |

### `Small_TaskInstances`

One buffer made on device 0 with an instance on device 1, each with bytes of its own.

| Test | What it proves |
| --- | --- |
| `Regression_APullReadsTheInstanceOfTheTasksOwnDevice` | A task of a node on device 1 is served the bytes of device 1. |
| `Regression_AnOutputLandsInTheInstanceOfTheTasksOwnDevice` | Its output changes the instance on device 1 and not the one at home. |
| `ABufferWithNoInstanceThereIsReadAtItsHome` | With no instance on device 1 the bytes come from the buffer's home. |

### `Small_UpdatedBuffers`

A buffer as a dispatch leaves it: read at one version and written at the next.

| Test | What it proves |
| --- | --- |
| `Regression_TheVersionTheTaskReadsIsServedAfterTheDispatchRaisedIt` | A pull of the version read gets the bytes, although the buffer is already at the version written. |
| `TheBufferKeepsItsBytesUntilTheTaskFinishes` | Both chunks arrive and the buffer is unchanged; after `finish_task` it holds them. |
| `Regression_AnUpdateIsWrittenThoughANeighbourRaisedTheVersion` | The version rises once more between the last chunk and `finish_task`, which still writes the update and answers `Whole`. |
| `Regression_ATaskTakenBackLeavesTheBytesItsNextRunReads` | `forget_task` after the first chunk leaves every byte as it was. |
| `Regression_ATaskWhoseOutputIsNotWholeLeavesTheBytesItsNextRunReads` | `finish_task` with a chunk missing answers `Incomplete` and writes nothing. |
| `Regression_AnUpdateTheDeviceRefusesAtTheEndIsTorn` | A copy refused inside `finish_task` makes it answer `Torn`, not `Incomplete`, so the task is not run again on what is left. |
| `APartWritesItsRunsAndNothingBetweenThem` | A part that updates its operand writes its two runs and leaves the bytes between them. |

### `Small_TaskEnd` and `Medium_TaskEnd`

The medium cases hold a copy on a second thread and end its task from the test's.

| Test | What it proves |
| --- | --- |
| `Regression_AChunkOfATaskThatWasTakenBackIsRefusedAndWritesNothing` | After `forget_task` a chunk of the task is `Unexpected` and changes no byte. |
| `Regression_AStreamStopsWhenNoTaskReadsItsVersionAnyMore` | A stream whose task was taken back ends with `BUFFER_ABORT`, reason `Gone`. |
| `AStreamGoesOnForAnotherTaskOfItsWorkerThatReadsTheVersion` | With a second reader open on the same worker the stream runs to its last chunk. |
| `Regression_TheEndOfATaskWaitsForTheOutputChunkBeingWritten` | `forget_task` does not return while a chunk of the task is being written. |
| `Regression_TheEndOfATaskWaitsForTheInputChunkBeingRead` | Nor while one is being read. |

## test_shared_buffers.cpp

The tests cover `SharedBuffers` alone, on buffers that a `SharedBufferRig` places in a handle table by
address. All but one run on one thread and are small.

| Test | What it proves |
| --- | --- |
| `SharingAHandleAgainKeepsItsHandle` | Sharing the same handle again returns the same id and the same version. |
| `DistinctHandlesGetDistinctIDs` | A second handle gets an id of its own and its own size. |
| `BumpRaisesTheVersionOfALiveHandleAndLeavesAGoneOne` | `bump` writes the raised version into each live wire handle and leaves one whose id is gone as it was. |
| `BumpHandlesRaisesTheVersionOfASharedHandle` | `bump_handles` raises the version of a shared handle and ignores one that is not shared. |
| `ResolveMapsHandlesToWireHandlesInTheirOrder` | `resolve` returns wire handles in the order of the handles. |
| `ResolveRefusesAHandleThatIsNotShared` | `resolve` returns false when one handle is not shared. |
| `RefreshRewritesEachHandleToTheCurrentVersion` | `refresh` rewrites each wire handle's version. |
| `RefreshRefusesAHandleWhoseIDWasUnregistered` | `refresh` returns false once an id has been unshared. |
| `ReadCopiesExactlyTheRequestedChunk` | A 16-byte read at offset 10 lands in the middle of a guarded destination; the guard bytes on both sides stay. |
| `ReadEndingOnTheLastByteSucceeds` | A read that ends on the buffer's last byte succeeds. |
| `ReadOfNothingAtTheEndOnlyChecks` | A 0-byte read at the end succeeds. |
| `Small_SharedBuffersRefusedRead.ReturnsItsStatusAndCopiesNothing` | One byte past the end, an offset beyond the size, and an offset of 2^64 - 1 are `OutOfRange`; an unknown id is `Gone`. The destination keeps its guard bytes. |
| `Small_SharedBuffersRefusedWrite.ReturnsItsStatusAndWritesNothing` | A write past the end is `OutOfRange` and one to an unknown id is `Gone`. Neither changes a byte. |
| `AWriteLandsAtItsOffsetOnly` | A write lands at its offset and leaves the bytes around it. |
| `WriteLeavesTheVersionAsItWas` | A landed write does not raise the buffer's version. |
| `UnshareReturnsTheHandleOfASharedBufferOnce` | `unshare` returns the handle of a shared buffer, and the null handle for one that was never shared or was already released. |
| `AnUnregisteredBufferIsGone` | Lookups by handle and by id find nothing, and `read` and `write` report `Gone`. |
| `AHandleSharedAgainAfterUnshareStartsAtVersionOne` | A handle shared again after `unshare` starts at version 1. |
| `TheNullHandleIsNeverShared` | Sharing the null handle gives a buffer handle with the null id and a lookup finds nothing. |
| `ABufferWhoseInstanceIsGoneIsGoneToAReader` | A buffer whose handle was retired reads as `Gone` and copies nothing. |
| `ACopyUsesTheInstanceOfTheDeviceItNames` | With an instance on each of two devices, a read and a write that name one leave the other alone. |
| `ACopyOnADeviceWithNoInstanceIsGone` | A copy that names a device with no instance is `Gone`. |
| `ACopyTheDeviceRefusesFailsAndTheNextOneIsMade` | A refused copy is `Failed`, and the next one succeeds. |
| `ATaskUsesTheInstanceOfItsDeviceAndElseTheOneAtHome` | `instance_device` names the device asked for when it holds an instance, else the buffer's home. |
| `AHandleWithNoLiveInstanceHasNoDevice` | `instance_device` finds nothing for a handle that is not live. |
| `Medium_SharedBuffersTest.UnshareWaitsForTheCopyInProgress` | With a copy held on a second thread, `unshare` returns only after it. |

## test_task_transfers.cpp

`whole_buffer()` names a buffer's bytes as one run, and those of an empty buffer as one run of no bytes.

## compile_*.cpp

Each file includes one header alone, so the header carries every include it needs:
`buffer_exchange_log_category.hpp`, `chunk_status.hpp`, `copy_block_limits.hpp` and `task_end.hpp`. None
of them has behaviour of its own to test.
