# AdaptiveCpp.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# sycl/AdaptiveCpp.cmake — AdaptiveCpp's acpp driver. The contract every file of this kind keeps is
# in sycl/Toolchains.cmake.

include("${CMAKE_CURRENT_LIST_DIR}/WholeTarget.cmake")

set(SR_SYCL_TAKES_DRIVER_OPTIONS OFF)
# No Windows package is built with AdaptiveCpp, so its libraries have no name here and the install
# says that it found none.
set(SR_SYCL_RUNTIME_PATTERNS "")
set(SR_SYCL_OPTIONAL_LIBRARIES "")
# The tests its CPU backend fails, B-75 in docs/backlog/.
set(SR_SYCL_QUARANTINED_TESTS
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

function(sushiruntime_sycl_toolchain_find_compiler out)
    find_program(SR_ACPP_DRIVER NAMES acpp syclcc)
    set(${out} "${SR_ACPP_DRIVER}" PARENT_SCOPE)
endfunction()

macro(sushiruntime_sycl_toolchain_prepare_project)
endmacro()

# add_sycl_to_target() of the AdaptiveCpp package works on whole targets.
macro(sushiruntime_sycl_toolchain_configure)
    set(SR_SYCL_PER_SOURCE OFF)
    message(STATUS "SYCL toolchain: AdaptiveCpp (${CMAKE_CXX_COMPILER})")
endmacro()

# acpp reads its devices from ACPP_TARGETS. One the caller or a preset stated is kept; one an earlier
# configure resolved, which SR_ACPP_RESOLVED_TARGETS remembers, follows the GPUs of this one.
macro(sushiruntime_sycl_toolchain_publish_devices)
    if(SR_INTEL_GPU_DEVICE)
        message(WARNING
            "AdaptiveCpp compiles for an Intel GPU at run time and leaves "
            "SR_INTEL_GPU_DEVICE=${SR_INTEL_GPU_DEVICE} unused.")
    endif()
    if("${ACPP_TARGETS}" STREQUAL "" OR "${ACPP_TARGETS}" STREQUAL "${SR_ACPP_RESOLVED_TARGETS}")
        set(ACPP_TARGETS "${SR_GPU_ACPP_TARGETS}" CACHE STRING "AdaptiveCpp targets" FORCE)
        set(SR_ACPP_RESOLVED_TARGETS "${ACPP_TARGETS}" CACHE INTERNAL
            "The ACPP_TARGETS the last configure resolved")
    endif()
    set(SR_SYCL_DEVICES "${ACPP_TARGETS}")
    message(STATUS "GPU backend: AdaptiveCpp (ACPP_TARGETS=${ACPP_TARGETS})")
endmacro()

function(sushiruntime_sycl_toolchain_apply target sources device_sources host_headers)
    sushiruntime_sycl_apply_whole_target(${target} "${sources}" "" "")
endfunction()

function(sushiruntime_sycl_toolchain_runtime_folder out)
    get_filename_component(folder "${CMAKE_CXX_COMPILER}" DIRECTORY)
    set(${out} "${folder}" PARENT_SCOPE)
endfunction()
