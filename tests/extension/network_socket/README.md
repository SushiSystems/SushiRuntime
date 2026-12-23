# network_socket tests

The tests of the `network_socket` module, mirroring `modules/extension/network_socket/`.
`tests/extension/network_socket/CMakeLists.txt` builds them into `sr_network_socket_test_objects`, linked into `sr_extension_tests`. `sr
test` runs them with the rest; `sr run sr_extension_tests -- --gtest_filter='<pattern>'` runs
one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

The tests need no hardware and no network beyond loopback, so those that open a socket are medium. Every
listener binds port 0 and the test reads the port back, so two runs never compete for a port. No test
sleeps: each waits inside a socket call with a 10 s limit that loopback never reaches, or with a 20 ms
limit for a call that must time out. `loopback_link.hpp` holds the two limits, the loopback addresses,
`LoopbackLink` with the two ends of a connection, `open_link()`, which connects them, and
`refuse_option()`, a setter that refuses every option.

## test_socket.cpp

The file tests `Socket`. Three fixtures open the sockets: `Medium_ListeningSocketTest` binds an IPv4
listener, `Medium_ConnectedSocketTest` adds a connected client and server pair, and
`Medium_IPv6SocketTest` does the same on `::1` and is reported as skipped, with the OS error, on a machine
where `::1` cannot be bound.

| Test | What it proves |
| --- | --- |
| `ALargeWriteArrivesWholeThroughAnExactRead` | The payload is 4 MiB and 3 bytes, more than the OS buffers of a loopback connection hold, so the write has to wait for the reader and the read has to collect many pieces. A thread writes while the test thread reads. |
| `AReplyArrivesWholeThroughAnExactRead` | A 5-byte reply from the accepted end arrives whole at the client. |
| `ARefusedNoDelayOnConnectIsLoggedOnceAndTheConnectionStands` | `connect()` given a setter that returns an OS error 4242 still returns `Ok` with an open socket, and `LogCapture` holds one `WARN` that names the listener's address and `(os error 4242)`. |
| `PeerEndpointNamesTheClient` | The accepted end names the client by the loopback host and a non-zero port. |
| `AnIdleReadTimesOut` | `read_exact` with nothing to read returns `Timeout` and no bytes. |
| `ShutdownEndsAWaitingRead` | `shutdown()` runs on the test thread while another thread is in `read_exact`, or about to enter it. Both orders end the read with `Closed`, which is what lets a transport stop its reader thread. |
| `AWriteToAClosedPeerReturnsClosedWithTheOSCause` | The regression test of finding DIST-01. The accepted end closes, the client reads until it sees the end of the stream, then writes until a write fails. On Linux a write to a reset connection raises SIGPIPE unless the send call suppresses it, and the signal would end the test program; the test passes only when the write returns `Closed` with the OS error and its text. |
| `AWriteAfterTheFailureReturnsClosedWithNoOSError` | The write after the failed one returns `Closed` with no OS error and no bytes, because the socket refuses to write again once a write has failed. |
| `ConnectingByNameReachesTheListener` | A connect by the name `localhost` to a listener bound to `127.0.0.1` succeeds and names the listener's port. Where the OS lists `::1` first, the connect is refused there and moves on to the next address. On Windows that refusal takes about two seconds. |
| `TheClientNamesItsPeer` | The client of an IPv6 connection names `::1` and the listener's port. |
| `BytesCrossTheConnection` | 64 bytes written on one end of an IPv6 connection arrive on the other. |

## test_listener.cpp

The file tests `Listener`. `Medium_ListenerTest` binds an IPv4 listener.

| Test | What it proves |
| --- | --- |
| `Small_ListenerTest.ABindAddressWithoutAHostIsRefused` | `listen` with an empty host returns `InvalidArgument` and says that the address has no host. |
| `AnOpenListenerKeepsItsAddress` | A second `listen` on an open listener returns `InvalidArgument`, and the listener keeps its port. |
| `AnIdleAcceptTimesOut` | `accept` with no client returns `Timeout` and leaves the socket closed. |
| `BindInUseNamesPortAndCause` | A second listener binds the port of the first. The result must name the `bind` call, carry the OS error and its text, and `describe()` must print the port, so the log line of finding DIST-17 can be built from it. |
| `ARefusedNoDelayOnAcceptIsLoggedOnceAndTheConnectionStands` | `accept()` given a setter that returns an OS error 4242 still returns `Ok` with an open socket, and the one `WARN` names `a client of` the listener's address and `(os error 4242)`. |
| `Medium_IPv6ListenerTest.AListenerReportsItsLoopbackHost` | A listener bound to `::1` reports `::1` as its host. It is reported as skipped where `::1` cannot be bound. |

## test_socket_wait.cpp

The file tests `wait_any_readable()` on a listener and two connected pairs over loopback, so every test is
medium. The wait that must time out lasts 20 ms; every other one ends as soon as its socket is ready.

| Test | What it proves |
| --- | --- |
| `Medium_SocketWait.AWaitOnSilentSocketsTimesOutWithNothingMarked` | A wait on sockets with nothing to read returns `Timeout`, and no entry is set. |
| `Medium_SocketWait.TheSocketWithBytesIsMarked` | Of several sockets only the entry of the one that has bytes is set. |
| `Medium_SocketWait.ASocketThatEndedIsMarked` | A socket whose other end closed is set, so its owner learns of the end. |
| `Medium_SocketWait.AListenerWithAConnectionIsMarked` | A listener is set when a connection waits to be accepted. |

## test_socket_result.cpp and test_socket_option.cpp

The two files test the module's free functions.

| Test | What it proves |
| --- | --- |
| `Small_SocketResultTest.DescribeNamesTheCallTheAddressTheCauseAndTheError` | `describe()` writes `bind 10.0.0.7:7070: address in use (os error 98)` for a result that holds all four. |
| `Small_SocketResultTest.DescribeLeavesOutWhatTheCallDidNotGive` | Without an address and an OS error the words are `recv: timed out`. |
| `Small_SocketOptionTest.AnOptionOfASocketThatIsNotOpenReturnsTheOSError` | `set_socket_option()` on no socket returns an error, not 0. |

## compile_native_socket_handle.cpp and compile_network_socket_log_category.cpp

Each file includes one header alone, `native_socket_handle.hpp` and `network_socket_log_category.hpp`, so
the header carries every include it needs. Each holds a constant, which has no behaviour of its own to test.
