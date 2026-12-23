# transport tests

The tests of the `transport` module, mirroring `modules/extension/transport/`.
`tests/extension/transport/CMakeLists.txt` builds them into `sr_transport_test_objects`, linked into `sr_extension_tests`. `sr test` runs
them with the rest; `sr run sr_extension_tests -- --gtest_filter='<pattern>'` runs one program
alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## test_endpoint.cpp

The file tests `Endpoint`: parsing, the message of a refusal and formatting back. It is pure string work, so
every test is small.

| Test | What it proves |
| --- | --- |
| `ParseTable` | The table holds each accepted form (`host:port`, `[ipv6]:port`, port 0) and one text per refusal status. An IPv6 address without brackets is refused, because its last group would read as a port. |
| `ParseFailureSaysWhatWasWrongWithWhichText` | The refusal message quotes the text and names both accepted forms. |
| `Small_EndpointFormat.FormatIsTheHostPortForm` | The log form is `host:port`, with an IPv6 host in brackets. |
| `Small_EndpointFormat.FormatParsesBack` | The log form of each endpoint parses back to the same host and port. |

## test_buffer_handle.cpp

The file tests `BufferHandle`: it names its buffer by a `GlobalHandle`.

| Test | What it proves |
| --- | --- |
| `ADefaultHandleNamesNoBuffer` | A default handle has the null global handle, version 0 and size 0. |
| `AHandleKeepsTheWholeGlobalHandle` | A handle that names a global handle returns both of its 64-bit words unchanged. |

## test_message_type.cpp

The file tests `MessageType`: seventeen types from 1 and the bytes that name none.

| Test | What it proves |
| --- | --- |
| `Small_MessageTypeByte.IsAMessageTypeOnlyFromOneToSeventeen` | Bytes 1 and 17 name a type; bytes 0 and 18 name none. |
| `Small_MessageType.TheEndsOfTheRangeHaveTheirNames` | The first type is `HELLO` and the last `REGISTER`. |
| `Small_MessageTypeUnknownByte.ANameIsUnknown` | `message_type_name` of a byte outside the enumeration is `UNKNOWN`. |

## test_recording_transport_events.cpp

The file tests `RecordingTransportEvents` through the `TransportEvents` port. It calls the port by hand
and starts no transport, so every test is small; a wait is given no time, so it answers from what was
recorded.

| Test | What it proves |
| --- | --- |
| `Small_RecordingTransportEvents.RecordsAFrameWithACopyOfItsPayload` | A frame keeps its peer, type, flags and payload, and the copy does not change when the caller's bytes do. |
| `Small_RecordingTransportEvents.SelectsFramesOfOneTypeInArrivalOrder` | `frames_of()` and `frame_count()` select one type and keep the order of arrival. |
| `Small_RecordingTransportEvents.RecordsConnectionsAndLossesInOrder` | Connections and losses come back in the order they were reported, a loss with its cause and text. |
| `Small_RecordingTransportEvents.RecordsARefusedConnection` | A refusal keeps its cause, its address and its text. |
| `Small_RecordingTransportEvents.RecordsTheCauseOfAnAbandonedConnect` | The cause of an abandoned connect is kept. |
| `Small_RecordingTransportEvents.AWaitIsTrueExactlyFromItsCount` | Each wait is true when its count is reached and false above it, for connections, losses, refusals, abandoned connects and frames of one type. |

## test_transport.cpp

The file tests the vocabulary of `transport.hpp`.

| Test | What it proves |
| --- | --- |
| `Small_TransportResult.IsOkOnlyForOk` | `is_ok()` is true for `Ok` and false for every other start status. |

## test_transport_lifecycle.cpp

The file tests `TransportLifecycle` with openings and closings that only count, so every test is small.

| Test | What it proves |
| --- | --- |
| `StartReturnsWhatTheOpeningReturned` | The status and the text of the opening come back unchanged. |
| `RunsFromBeforeTheOpeningUntilBeforeTheClosing` | `is_running()` is true inside the opening and false inside the closing. |
| `ASecondStartIsRefused` | A second start opens nothing, returns `AlreadyStarted` with the transport's name and leaves the first running. |
| `ARefusedOpeningLeavesNothingToClose` | After an opening that failed the lifecycle does not run, a stop closes nothing and no start follows. |
| `StopClosesOnce` | The closing runs at the first stop only. |
| `NoStartFollowsAStop` | A stop before the start closes nothing; the start after it returns `Failed` and says why. |
