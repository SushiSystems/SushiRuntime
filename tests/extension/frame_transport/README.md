# frame_transport tests

The tests of the `frame_transport` module, mirroring `modules/extension/frame_transport/`.
`tests/extension/frame_transport/CMakeLists.txt` builds them into `sr_frame_transport_test_objects`, linked into `sr_extension_tests`. `sr
test` runs them with the rest; `sr run sr_extension_tests -- --gtest_filter='<pattern>'` runs
one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## test_outbox.cpp

The file covers `Outbox` with no transport and no thread, so every test is small. Its streams are real
pull streams: each answers the pull of a task the test opened in a `BufferExchange` over a
`TestSupport::SharedBufferRig`, one 4 KiB chunk per frame. A frame is told apart by the buffer id and the
offset it carries.

| Test | What it proves |
| --- | --- |
| `ControlFramesComeBeforeAnyFrameOfAStream` | Two control frames pushed after a stream come out of `pop()` in order before the stream's first frame. |
| `PopOnAnEmptyOutboxTimesOut` | `pop()` reports `Timeout` when nothing is queued. |
| `AStreamLeavesTheOutboxWithItsFinalFrame` | The stream stays queued after its first frame and is gone once its final frame is popped. |
| `StreamsTakeTurns` | Two streams of 3 and 2 frames come out as first, second, first, second, first. |
| `TheControlQueueRefusesAFrameAtItsCapacity` | An outbox of capacity 2 returns `QueueFull` for the third control frame and keeps a depth of 2. |
| `APopMakesRoomInTheControlQueue` | After one `pop()` the full queue accepts a frame again. |
| `AnOversizedPayloadIsTooLongWhateverTheQueueHolds` | A payload of 1 MiB plus one byte returns `TooLong` on a full queue. |
| `APayloadOfExactlyTheFrameLimitIsNotTooLong` | A payload of exactly 1 MiB is refused as `QueueFull` on a full queue, not as `TooLong`. |
| `CloseDropsTheQueuedStreams` | `close()` removes the queued stream at once. |
| `CloseRefusesLaterPushes` | After `close()` a control push and a stream push return `UnknownPeer`. |
| `ControlQueuedBeforeCloseStillComesOut` | The control frame queued before `close()` still comes out of `pop()`, and the next `pop()` returns `Closed`. |

## test_frame_sending.cpp

The file tests send_message(): one control frame of the message's type, whose payload decodes back.
`Small_FrameSending` joins the master endpoint and a worker endpoint of one `InProcessFabric`; the
worker's `RecordingTransportEvents` keep what arrives. Both endpoints are threadless: they share one
`SeededExecutor` and a `ManualClock`, and a test steps the executor until the frames are delivered, so
every test is small.

| Test | What it proves |
| --- | --- |
| `Small_FrameSending.AMessageLeavesAsOneFrameOfItsType` | A PING arrives at the worker as one frame of its type whose payload carries its token. |
| `Small_FrameSending.AnUnknownPeerIsReportedAsTheTransportSaidIt` | A peer the master never saw comes back as `UnknownPeer`, the status of `Transport::send()`. |

## test_control_frame.cpp

The file tests `send_control()` between the two threadless endpoints of an `ExecutorFabric`, with a
`TestRunner::LogCapture` at DEBUG. Every test is small.

| Test | What it proves |
| --- | --- |
| `Small_ControlFrame.AQueuedFrameArrivesAndLogsNothing` | A PING to the connected worker arrives, and the `frame_transport` category holds no record. |
| `Small_ControlFrame.ARefusedFrameLogsOneDebugLine` | A GOODBYE to a peer the master never saw logs one DEBUG with the frame's name, the peer and the reason. |
| `Small_ControlFrame.EverySendStatusHasWordsOfItsOwn` | `send_status_words()` gives five different texts for the five values of `SendStatus`. |

## test_connect_schedule.cpp

The file tests `ConnectSchedule` with fixed times; it needs no transport and no clock.

| Test | What it proves |
| --- | --- |
| `Small_ConnectSchedule.TheWaitDoublesUpToTheCeiling` | Each failed attempt doubles the wait until it reaches the ceiling. |
| `Small_ConnectSchedule.TheAttemptsEndWhenTheTimeForTheFirstConnectionIsOver` | The attempts end at `connect_timeout`, and the last wait before it ends just after it. |
| `Small_ConnectSchedule.TheLimitDoesNotApplyAfterTheFirstConnection` | A worker that connected once is not bound by `connect_timeout` again. |
| `Small_ConnectSchedule.ALongConnectionStartsTheBackoffOver`, `AShortConnectionKeepsTheBackoff` | A connection that lasted as long as the ceiling starts the wait over; a master that drops each connection at once is not tried without a pause. |
| `Small_ConnectSchedule.ALossIsTheEndWhenReconnectingIsOff` | With `reconnect` off the first loss gives no further wait. |
| `Small_ConnectSchedule.AWrongAnswerBeforeTheFirstConnectionIsTheEnd` | An endpoint that never connected gets no wait after a wrong answer. |
| `Small_ConnectSchedule.WrongAnswersAfterAConnectionEndAtTheRefusalLimit` | An endpoint that connected once goes on, and ends when wrong answers alone have filled the refusal limit. |
| `Small_ConnectSchedule.AFailureBetweenWrongAnswersStartsTheRefusalLimitOver`, `AConnectionBetweenWrongAnswersStartsTheRefusalLimitOver` | Either one starts the limit over. |

## test_guarded_events.cpp

| Test | What it proves |
| --- | --- |
| `Small_GuardedEvents.EventsThatReturnArePassedOnAndCauseNoLoss` | Each event reaches the receiver whole and causes no loss. |
| `Small_GuardedEvents.AConnectionEventThatThrowsIsALossWithItsWords` | A connection event that throws gives a `HandlerFailed` loss with the exception's words. |
| `Small_GuardedEvents.AFrameHandlerThatThrowsAnythingIsALoss` | A frame handler that throws no `std::exception` ends its peer as well. |
| `Small_GuardedEvents.AnEventWithNoConnectionThatThrowsIsOnlyLogged` | A throw from the loss, the refusal or the abandoned event is logged and ends nothing more. |

## test_logged_attempt.cpp

| Test | What it proves |
| --- | --- |
| `Small_LoggedAttempt.TheFirstFailureAndEveryTenthAreLogged` | Of the first thirty failures of a loop the 1st, 10th, 20th and 30th are logged. |

## compile_frame_transport_log_category.cpp

The file includes `frame_transport_log_category.hpp` alone, so the header carries every include it
needs. The header holds a constant, which has no behaviour of its own to test.
