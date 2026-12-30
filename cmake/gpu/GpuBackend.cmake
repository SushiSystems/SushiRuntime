# GpuBackend.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# gpu/GpuBackend.cmake — the GPU backend mechanism (Strategy pattern core).
#
# Single responsibility: provide the vocabulary a vendor backend uses to declare
# how it offloads, and one finalize step that has the SYCL toolchain publish those
# declarations on one target. It knows NOTHING about any specific vendor, each of which lives in
# its own file and calls the primitives below, nor about any toolchain, each of which spells the
# devices its own way (sushicore's cmake/sycl_toolchains/). Adding either never touches this file
# (Open-Closed).
#
# Accumulators (plain directory-scope vars; backend files are include()d into this
# same scope, so their appends are visible here at finalize time):
#   SR_GPU_DEVICES        seeded with cpu, which every build compiles for; accelerators append
#                         theirs: nvidia_gpu_sm_86, amd_gpu_gfx1036, spir64.
#   SR_GPU_DRIVER_OPTIONS options of DPC++'s driver such as -Xsycl-target-backend ...; never a
#                         path of this machine, since the options are exported. A toolchain with
#                         another driver leaves them out.
#   SR_GPU_DRIVER_BUILD_OPTIONS  driver options that name a path of this machine (a vendor's
#                         toolkit or device-library root). They reach the options through
#                         $<BUILD_INTERFACE:> only, so an installed package never carries them.
#   SR_GPU_NVIDIA         TRUE once an NVIDIA GPU was declared.
#   SR_GPU_PACKAGE_NEEDS_CUDA  TRUE once the toolchain published options that need a CUDA
#                         toolkit; the package config then finds the consumer's own.

set(SR_GPU_DEVICES "cpu")
set(SR_GPU_DRIVER_OPTIONS "")
set(SR_GPU_DRIVER_BUILD_OPTIONS "")
set(SR_GPU_NVIDIA FALSE)
set(SR_GPU_PACKAGE_NEEDS_CUDA FALSE)

# Per-vendor arch knobs. Each backend reads its own; unrelated backends ignore
# theirs.
#
# SR_CUDA_ARCH and SR_AMD_ARCH are deliberately NOT declared here. Resolving
# either means probing one vendor's hardware and failing when the answer is
# ambiguous, and this file must stay vendor-agnostic (see the header). More
# importantly, a hard failure here would fire on every unrelated build, since
# this file is included unconditionally. Each lives in its own backend file --
# gpu/Cuda.cmake and gpu/Rocm.cmake -- which DetectGpu.cmake includes only when
# that backend is actually selected.
#
# SR_INTEL_GPU_DEVICE stays here and keeps its empty default because empty is not
# a guess: it is the documented request for JIT spir64, which is a real choice
# rather than a stand-in for hardware nobody looked at.
set(SR_INTEL_GPU_DEVICE "" CACHE STRING
    "Intel GPU AOT device for spir64_gen (e.g. pvc, dg2, acm-g10); empty => JIT spir64")

# --- Backend-facing primitives -------------------------------------------------

# Register a device to compile kernels for, by its architecture: nvidia_gpu_sm_86,
# amd_gpu_gfx1030, spir64. One entry per architecture lets one binary carry several.
macro(sushiruntime_gpu_add_device _device)
    list(APPEND SR_GPU_DEVICES "${_device}")
endmacro()

# Append options of DPC++'s driver (e.g. -Xsycl-target-backend=... --offload-arch=...).
macro(sushiruntime_gpu_add_driver_option)
    list(APPEND SR_GPU_DRIVER_OPTIONS ${ARGN})
endmacro()

# Append driver options that hold a path of the build machine (--cuda-path=...). They apply to
# this tree's compiles and links and are left out of the exported options.
macro(sushiruntime_gpu_add_driver_build_option)
    list(APPEND SR_GPU_DRIVER_BUILD_OPTIONS ${ARGN})
endmacro()

# --- Toolkit search paths ------------------------------------------------------

# sushiruntime_gpu_versioned_prefixes(<out_var> <glob>...)
#   Expand install-prefix globs into real directories, newest first.
#
# find_program's PATHS does NOT glob -- a pattern like /usr/local/cuda-*/bin is
# taken as a literal directory name and simply never matches. That was a live
# defect: the vendor toolkits do not put themselves on PATH, so those versioned
# prefixes were the whole reason the search was written, and passing them raw
# meant a machine whose only CUDA lived at /usr/local/cuda-12.6 (an install with
# no /usr/local/cuda symlink, or several versions side by side) reported "no
# accelerator toolkit found" and quietly built CPU-only -- exactly the outcome
# those PATHS entries were added to prevent.
#
# Newest first, because find_program takes the first match and a machine with
# several toolkits installed wants the newest one. NATURAL ordering is what makes
# that true: a plain sort compares text, which puts cuda-9.0 above cuda-12.6.
function(sushiruntime_gpu_versioned_prefixes out_var)
    file(GLOB expanded ${ARGN})
    list(SORT expanded COMPARE NATURAL)
    list(REVERSE expanded)
    set(${out_var} "${expanded}" PARENT_SCOPE)
endfunction()

# --- Arch resolution: the shape the accelerator backends share -----------------
#
# CUDA and ROCm answer the same question — "which architectures am I building
# for?" — by the same steps: probe the hardware, collapse duplicates, dispatch on
# how many distinct answers came back, publish the result, reject anything
# malformed. Only the probe differs (nvidia-smi vs rocm_agent_enumerator, two
# unrelated output formats), so the probe stays in the vendor file and every step
# downstream of it lives here, parameterised by vocabulary rather than by vendor.
# This file still knows no vendor: it is handed the words it prints.
#
# Macros, not functions, and positional parameters, not cmake_parse_arguments:
#
#   * The no-GPU path must `return()` out of the *vendor file* so DetectGpu.cmake
#     regains control and reads SR_GPU_BACKEND_DECLINED. Only a macro's paste
#     semantics let a return() reach that far; from a function it would return
#     from the function alone. The resolved arch must land in the caller's scope
#     for the same reason.
#   * A macro's ${ARGN} is re-expanded, which splits any argument containing a
#     semicolon — and these take docstrings that show CMake list syntax ("61;86").
#     Named positional parameters bind per-argument and keep such a string whole.
#
# Both take the *names* of the variables they read and write, so a list crosses
# the boundary as one variable rather than as flattened arguments.

# Drop the architectures an earlier configure of this tree found, so that the probe runs
# again and a card added since is compiled for. One the caller stated is kept.
macro(sushiruntime_gpu_forget_found_arch _var)
    if(DEFINED ${_var} AND DEFINED ${_var}_FOUND AND "${${_var}}" STREQUAL "${${_var}_FOUND}")
        unset(${_var})
        unset(${_var} CACHE)
    endif()
    unset(${_var}_FOUND CACHE)
endmacro()

# Take the architectures `sr` names for the GPUs of this machine in place of a probe. One the
# caller stated stays, and a backend the caller named probes for itself. An empty list says that
# no GPU of this vendor is served, so the backend declines.
macro(sushiruntime_gpu_take_machine_arch _var _machine_var)
    if(DEFINED ${_machine_var} AND NOT SR_GPU_BACKEND_EXPLICIT AND "${${_var}}" STREQUAL "")
        if("${${_machine_var}}" STREQUAL "")
            set(SR_GPU_BACKEND_DECLINED TRUE)
            return()
        endif()
        set(${_var} "${${_machine_var}}")
        set(${_var}_FOUND "${${_var}}" CACHE INTERNAL "The value of ${_var} the probe found")
    endif()
endmacro()

# Turn the probe's findings into a resolved architecture, or decline/fail when
# there were none.
#
#   _var             name of the arch variable to write (SR_CUDA_ARCH)
#   _candidates_var  name of the list the vendor's probe filled, deduplicated
#   _backend         SR_GPU_BACKEND value that selects this vendor (cuda)
#   _probe           the probe's program name, for the prose (nvidia-smi)
#   _noun            what one entry is called (compute capability)
#   _examples        a concrete flag with a few real values, quoted into both
#                    the decline warning and the hard failure
macro(sushiruntime_gpu_resolve_arch _var _candidates_var _backend _probe _noun _examples)
    list(LENGTH ${_candidates_var} _sr_ra_count)

    if(_sr_ra_count EQUAL 1)
        set(${_var} "${${_candidates_var}}")
        message(STATUS "GPU auto-detect: ${_probe} reports one ${_noun} "
                       "-> ${_var}=${${_var}}")

    elseif(_sr_ra_count EQUAL 0)
        # How loudly this fails depends on who asked for the backend. Auto-detect
        # selected it by finding a toolkit, which says a compiler is installed,
        # not that a card is present -- the usual shape of a CI or artifact build
        # box. Killing the build there would make "auto" a mode that fails on a
        # machine it was supposed to figure out, so it declines and
        # DetectGpu.cmake demotes to the CPU strategy. An explicit
        # -DSR_GPU_BACKEND=<vendor> is a stated intent, and stating it without an
        # architecture is the omission this whole mechanism exists to refuse.
        if(NOT SR_GPU_BACKEND_EXPLICIT)
            message(WARNING
                "${_backend} was auto-selected because this build can compile for its GPUs, "
                "but ${_probe} reports no ${_noun}, so ${_var} cannot be resolved. "
                "Falling back to the CPU/OpenCL path."
                " To build ${_backend} offload on a machine with no such GPU, "
                "state both explicitly: -DSR_GPU_BACKEND=${_backend} together "
                "with e.g. ${_examples}")
            set(SR_GPU_BACKEND_DECLINED TRUE)
            return()
        endif()
        message(FATAL_ERROR
            "${_var} could not be resolved: ${_probe} is unavailable or reported "
            "no ${_noun}, and there is no default to fall back on.\n"
            "Pass the target explicitly, e.g. ${_examples}. A build machine with "
            "no such GPU must always state its target this way.")

    else()
        # Several different cards. Target all of them rather than electing one:
        # the set is the honest reading of what is installed, and electing
        # whichever the probe listed first would be exactly the guess this
        # mechanism refuses. Announced loudly, because the build just got longer
        # by a factor nobody typed.
        string(REPLACE ";" ", " _sr_ra_list "${${_candidates_var}}")
        set(${_var} "${${_candidates_var}}")
        message(STATUS "GPU auto-detect: ${_probe} reports more than one ${_noun} "
                       "(${_sr_ra_list}); building for all of them. Narrow with "
                       "-D${_var}=<value> to cut build time and binary size.")
    endif()
    set(${_var}_FOUND "${${_var}}" CACHE INTERNAL "The value of ${_var} the probe found")
endmacro()

# Leave out each architecture the toolchain compiles no kernel for, such as that of a card newer
# than the compiler. A card the probe found costs a warning, and the backend declines when none is
# left. An architecture the caller stated stops the configure.
macro(sushiruntime_gpu_leave_out_refused_arch _var _device_prefix _noun)
    set(_sr_lo_refused "")
    foreach(_sr_lo_arch IN LISTS ${_var})
        sushi_sycl_takes_device(_sr_lo_taken "${_device_prefix}${_sr_lo_arch}")
        if(NOT _sr_lo_taken)
            list(APPEND _sr_lo_refused "${_sr_lo_arch}")
        endif()
    endforeach()
    if(_sr_lo_refused)
        string(REPLACE ";" ", " _sr_lo_report "${_sr_lo_refused}")
        if(NOT DEFINED ${_var}_FOUND)
            message(FATAL_ERROR
                "${_var} names ${_sr_lo_report}, and ${CMAKE_CXX_COMPILER} compiles for no such "
                "${_noun}. State one it knows, or build with another SYCL toolchain.")
        endif()
        message(WARNING
            "This machine has a GPU of the ${_noun} ${_sr_lo_report}, and ${CMAKE_CXX_COMPILER} "
            "compiles for no such GPU. The build leaves it out and serves every other device. "
            "Another SYCL toolchain can add it.")
        list(REMOVE_ITEM ${_var} ${_sr_lo_refused})
        set(${_var}_FOUND "${${_var}}" CACHE INTERNAL "The value of ${_var} the probe found")
        if(NOT ${_var})
            set(SR_GPU_BACKEND_DECLINED TRUE)
            return()
        endif()
    endif()
endmacro()

# Publish the arch as a cache entry and reject anything that is not one.
#
# Runs unconditionally, unlike the resolution above: an arch the user stated on
# the command line skips the probe entirely but must still be cached and checked.
#
#   _var      name of the arch variable (SR_CUDA_ARCH)
#   _noun     what a valid entry is, phrased to follow "which is not "
#   _pattern  regex every entry must match
#   _hint     one sentence showing the accepted spelling
#   _doc      the cache docstring
#
# _doc arrives as a single parameter, which is the point: set()'s cache signature
# takes exactly one docstring, and adjacent quoted strings do not concatenate in
# CMake. Split across several, the call silently stops matching that signature and
# degrades into a plain set() whose value becomes the arch *plus* the words CACHE,
# STRING and the doc text — which the loop below then reports as a malformed arch.
#
# FORCE, because the value being published is the answer this configure arrived at
# and the cache may already disagree. Without it, an existing entry wins and the
# normal variable holding the resolved arch is dropped -- which is what an empty
# -DSR_CUDA_ARCH= did: the probe ran, announced "SR_CUDA_ARCH=89", and then lost
# it to the empty cache entry, leaving an sm_ triple with no architecture in it and
# no offload target added at all. The STATUS line said 89 while the build carried
# nothing. Forcing cannot overwrite a stated arch with something else, because a
# stated arch is what skipped the probe: the value written back is the same one.
macro(sushiruntime_gpu_publish_arch _var _noun _pattern _hint _doc)
    set(${_var} "${${_var}}" CACHE STRING "${_doc}" FORCE)

    foreach(_sr_pa_arch IN LISTS ${_var})
        if(NOT _sr_pa_arch MATCHES "${_pattern}")
            message(FATAL_ERROR
                "${_var} contains '${_sr_pa_arch}', which is not ${_noun}. ${_hint}")
        endif()
    endforeach()
endmacro()

# --- Finalize: publish the declared devices ------------------------------------
#
# A macro so what the toolchain sets lands in the caller's (root) scope. Device flags are
# published on the sushiruntime_gpu_offload INTERFACE target (SushiRuntime::gpu_offload) and
# on nothing else: sushi_sycl_target() reads them for this tree's device units and binaries,
# and for a consumer's the same way.
macro(sushiruntime_gpu_finalize)
    if(NOT TARGET sushiruntime_gpu_offload)
        add_library(sushiruntime_gpu_offload INTERFACE)
        add_library(SushiRuntime::gpu_offload ALIAS sushiruntime_gpu_offload)
        set_target_properties(sushiruntime_gpu_offload PROPERTIES EXPORT_NAME gpu_offload)
    endif()
    set(_sr_precise "")
    if(SR_DETERMINISTIC_FP)
        set(_sr_precise PRECISE_FP32)
    endif()
    sushi_sycl_publish_devices(SR_SYCL_DEVICES sushiruntime_gpu_offload
        DEVICES ${SR_GPU_DEVICES}
        OPTIONS ${SR_GPU_DRIVER_OPTIONS}
        BUILD_OPTIONS ${SR_GPU_DRIVER_BUILD_OPTIONS}
        ${_sr_precise})
    # The build machine's CUDA root stays out of the export set; the installed
    # SushiRuntimeConfig.cmake adds the consumer's own root (RW-74).
    get_target_property(_sr_published sushiruntime_gpu_offload INTERFACE_LINK_OPTIONS)
    if(SR_GPU_NVIDIA AND _sr_published)
        set(SR_GPU_PACKAGE_NEEDS_CUDA TRUE)
    endif()
    unset(_sr_precise)
    unset(_sr_published)
endmacro()
