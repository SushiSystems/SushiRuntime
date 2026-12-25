# master_link tests

The tests of the `master_link` module, mirroring `modules/extension/master_link/`.
`tests/extension/master_link/CMakeLists.txt` builds them into `sr_master_link_test_objects`, linked into
`sr_extension_tests`. `sr test` runs them with the rest; `sr run sr_extension_tests --
--gtest_filter='<pattern>'` runs one program alone.

A section is named after a test file, and a subsection after the test, helper or topic it describes.

## compile_master_link_log_category.cpp

The file compiles `master_link_log_category.hpp` on its own, so the header carries every include it needs.

## test_link_tick.cpp

The file tests the pure step with fixed points of time.

| Test | What it proves |
| --- | --- |
| `AnIdleLinkWaitsForAChange` | Nothing is due and no wake is asked for. |
| `ARegisteredLinkWakesAtTheEarlierOfTheHeartbeatAndTheWatch`, `ADueHeartbeatIsSentAndTheNextIsAnIntervalAway` | The heartbeat schedule, with and without a liveness watch. |
| `ASilentMasterIsClosedAtTheLivenessTimeout`, `AClosingLinkTakesNoSecondAction` | The watch closes once, at the timeout, and the link then waits for the loss. |
| `ALinkWithNoWelcomeRegistersAgainAfterAnInterval` | `REGISTER` is due again one interval after the last one, and not before. |
| `AnEndedLinkStopsItsTransportOnce`, `ALeavingLinkDoesNothing` | An ended link stops its transport once; a leaving one is left alone. |

## test_master_link.cpp

The file tests `MasterLink` over a worker `InProcessTransport` endpoint on an `ExecutorDrive` and a `ManualClock`: the test
calls the `on_*` events and `step()`, settles the fabric, and reads the frames sent and the
connections closed at the master end (`TestSupport::ExecutorFabric`).

| Test | What it proves |
| --- | --- |
| `Small_MasterLink.AConnectionSendsRegister` | One `REGISTER` carries the name, the build id, the operations, the job bound and the cache budget, and the link is not registered. |
| `Small_MasterLink.AWelcomeRegistersTheLink`, `ASecondWelcomeIsIgnored` | `WELCOME` registers the link and brings the chunk size; a second one on the connection changes neither. |
| `Small_MasterLink.ALinkWithNoWelcomeSendsRegisterAgain` | `REGISTER` goes out again one interval after the first. |
| `Small_MasterLink.AnEndedLinkStopsItsTransport`, `AConnectionAfterTheEndIsClosed` | An ended link stops its transport, which then refuses a send and connects no more, and a later connection gets no `REGISTER` and is seen closed at the master end. |
| `Small_MasterLink.PingGetsNoPongBeforeRegistration`, `ThePongCarriesTheFreeMemoryOfTheProbe` | A `PING` before `WELCOME` gets no `PONG`; after it the `PONG` carries the token and the probe's free memory. |
| `Small_MasterLink.ARegisteredLinkSendsAHeartbeatEveryInterval` | The `HEARTBEAT` carries what the probe returns and is sent once per interval. |
| `Small_MasterLink.ASilentMasterIsClosedAndTheLinkMayReconnect`, `AFrameFromTheMasterRestartsTheSilence` | The master is closed after the liveness timeout of silence, a frame restarts the count, and the lost link does not end. |
| `Small_MasterLink.ANewSessionIsToldFromAKnownOne` | The same session after a reconnect is `Registered`, another is `RegisteredNewSession`, and the reconnects are counted. |
| `Small_MasterLink.ALossAfterGoodbyeIsTheWorkersOwn` | After `say_goodbye()` a loss ends nothing, and `stop()` ends the link as `Stopped`. |
| `Small_MasterLink.ALossBeforeWelcomeNamesTheRejectThatCameBefore`, `ALoopOfLossesBeforeWelcomeWritesOneLineInTen` | A loss before `WELCOME` ends nothing, its WARN holds the words of the `REJECT`, and 19 such losses write 2 lines. |
| `Small_MasterLink.ARefusalIsLoggedWithItsAddressAndCause` | The WARN of a refused connection names the master's address and the cause, and the link goes on. |
| `Small_MasterLinkEnd.AnAbandonedConnectEndsByTheLastRefusal` | One row per cause of the last refusal: the end it gives a worker that never registered, and one ERROR with the transport's cause and what to do. |
| `Small_MasterLink.AnAbandonedConnectEndsByWhetherTheLinkEverRegistered`, `AConnectionClearsTheRefusalBeforeIt` | Without a refusal since the last connection the end is `MasterLost` after a registration and `MasterUnreachable` before one. |
| `Small_MasterLink.Regression_AMasterThatSaysGoodbyeIsNotLost`, `AGoodbyeBeforeWelcomeWarnsNobody` | The link closes the connection of a master that says `GOODBYE`, and the loss after it logs no WARN, before a `WELCOME` as after one. |
| `Small_MasterLink.NoHeartbeatIsDueAfterAGoodbye`, `AGoodbyeOnAnotherConnectionChangesNothing` | A link whose master left sends nothing more, and a `GOODBYE` of an older connection closes and changes nothing. |
| `Small_MasterLink.AGoodbyeForLivenessIsALossWithItsReason` | A master that gives the worker up is a master lost: the WARN names the reason of its `GOODBYE`. |
| `Small_MasterLinkGoodbye.AnAbandonedConnectEndsByTheReasonOfTheGoodbye` | One row per reason: `Detach` and `Shutdown` end the link as `MasterLeft` with no ERROR, `Liveness` as `MasterLost` with one. |
| `Small_MasterLink.AConnectionClearsTheGoodbyeBeforeIt`, `ARefusalAfterTheGoodbyeDecidesTheEnd` | What happens after a `GOODBYE` decides the end: a new connection that is then lost, or a refusal. |
| `Medium_MasterLinkThread.TheThreadSendsHeartbeatsUntilStopped` | The started thread sends `HEARTBEAT`s on the machine clock and `stop()` joins it. |

## test_master_connection.cpp

| Test | What it proves |
| --- | --- |
| `Small_MasterConnection.AnOpenConnectionIsNamedByItsAddress` | `endpoint_of()` gives the address of the open connection. |
| `Small_MasterConnection.AConnectionThatEndedIsNamedByItsNumber` | A peer that is not the open connection is named by its number. |
| `Small_MasterConnection.TheLateEndOfAnEarlierConnectionLeavesTheOpenOne` | The end of an older connection does not close the newer one. |
| `Small_MasterConnection.AWaitTellsAnOpenConnectionFromOneThatEnded` | `wait_until_closed()` answers false for a connection that stays open and true for one that ended. |
| `Medium_MasterConnection.TheEndOfAConnectionWakesTheThreadThatWaits` | A thread that waits returns when another thread closes the connection. |
