# SushiRuntimeQuarantinedTests.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# The tests that no gating run holds, each with its issue in docs/backlog/. A test leaves the list
# with the commit that makes it pass.

# Suite.Case names of the intermittent tests.
set(SR_QUARANTINED_TESTS
    # B-67: fails under four parallel test jobs.
    Medium_DataHandlesDeathTest.StateStopsOnAWindowPastTheEnd
    # B-160: a 4-byte Shared USM allocation was refused once in a death test's child.
    Medium_DataHandleWindowDeathTest.StopsOnAWindowThatDoesNotFit/*
    Medium_LateBindingsDeathTest.ASlotTheHostCannotReadStopsTheCallThatNamesIt/*
    # B-163: failed once under an 8-job medium run.
    Medium_RuntimeSession.ResolvesEverySubmitThreadToAnEnclosingZone
    # B-223: lost a span once on the oneAPI job.
    Medium_RuntimeSession.ARunAsyncStepWaitedForLateStillLandsInItsPeriod
)

# SR_QUARANTINED_TESTS_<toolchain>: the tests that fail on that SYCL toolchain alone.
set(SR_QUARANTINED_TESTS_adaptivecpp
    # B-75: its CPU backend fails them.
    Medium_UsmAllocatorFailure.LogsTheRefusedRequest
    Medium_MemoryExchangeImport.AKindTheDeviceDoesNotImportIsRefusedByName
    Medium_PlacementScopeDevice.AKindOrMemoryNoDeviceHasIsAbsent
    Medium_RuntimeSession.ResolvesEverySubmitThreadToAnEnclosingZone
    Medium_InteropBorrow.ARangeCopyReachesBorrowedMemoryTheRuntimeDidNotAllocate
    # B-173: a held host step on the part queue stops the split behind it.
    Medium_SplitDispatch.ANoneJoinEventWaitsOnEveryPart
    Medium_SplitDispatch.TheNodeEventDoesNotWaitOnUnrelatedWorkOnThePartsQueue
    # B-173: the tests AdaptiveCpp failed in November.
    Medium_SYCLUSMSource/USMSourceContract/0.AnAllocationReportsItsKindAndForeignMemoryNone
    Medium_MemoryExchangeImport.AnImportWithNoKindIsRefused
    Medium_DistributedTcpFaultsTest.MasterKilledWorkerSurvivesAndReconnects
    Medium_DistributedTcpFaultsTest.ThrottledTransferKeepsWorkerAlive
    Medium_DistributedTcpFaultsTest.OversizedLengthClosesPeerNotProcess
    Medium_DistributedTcpFaultsTest.ManyChunkBufferCrossesIntact
    Medium_DistributedTcpFaultsTest.GarbageBytesClosedMasterLives
    Medium_DistributedTcpFaultsTest.DispatchReturnsWhilePeerStalled
    Medium_DistributedTcpFaultsTest.StalledLinkReapedThenWorkerRejoins
    Medium_NestedRunProbe.WorkerKernelRunningAGraphOfItsOwnRuntimeIsRefused
    Medium_NestedRunProbe.TheWorkerRuntimeIsUsableAfterTheRefusal
    Medium_NestedRunProbe.WorkerKernelRunsAGraphOfASecondRuntime
    Medium_DispatchExecutorTest.KernelSeesBufferSizes
    Medium_DispatchExecutorTest.DispatchesOverDisjointBuffersAreInFlightTogether
    # KI-48.
    Medium_SplitDispatch.TheJoinDoesNotWaitOnUnrelatedWorkOnThePartsQueue
)
list(APPEND SR_QUARANTINED_TESTS ${SR_QUARANTINED_TESTS_${SUSHI_SYCL_TOOLCHAIN}})
