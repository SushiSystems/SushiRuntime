# SushiRuntimeInstall.cmake
# SushiRuntime - https://github.com/SushiSystems/SushiRuntime
# Copyright (c) 2026-present Mustafa Garip & Sushi Systems
# Licensed under the Apache License 2.0. See LICENSE.

# Installs and exports the library, its headers and its package files.

include("${CMAKE_CURRENT_LIST_DIR}/SushiRuntimeRedistributables.cmake")

# Install layout and the package's own location. GNUInstallDirs is what makes an
# install respect a distribution's conventions (lib64, multiarch) instead of
# hardcoding "lib"; SR_INSTALL_CMAKEDIR is where find_package(SushiRuntime) looks.
include(GNUInstallDirs)
set(SR_INSTALL_CMAKEDIR "${CMAKE_INSTALL_LIBDIR}/cmake/SushiRuntime"
    CACHE STRING "Where the SushiRuntime CMake package files are installed")

# Installs the `sushiruntime` target, the umbrella and the public module targets, the include roots of the public modules, the export
# set and the package configuration files. Call it after sushiruntime_compose_library().
function(sushiruntime_install_package)
    # A module declared INTERNAL is absent from this list, so its headers are not installed.
    get_property(include_roots GLOBAL PROPERTY SUSHIRUNTIME_PUBLIC_INCLUDE_ROOTS)

    get_property(module_targets GLOBAL PROPERTY SUSHIRUNTIME_EXPORTED_MODULE_TARGETS)

    # The export set carries the library, the umbrella, one target per public module, the
    # floating-point contract they link and the device targets this build compiled its kernels
    # for. CMake refuses to export a target whose interface names a target no export set
    # contains, so sushiruntime_deterministic_fp is in the set; SushiRuntime::gpu_offload is
    # there so a consumer's kernels reach the same devices as the runtime's.
    install(TARGETS sushiruntime sushiruntime_umbrella ${module_targets}
        sushiruntime_deterministic_fp sushiruntime_gpu_offload
        EXPORT SushiRuntimeTargets
        LIBRARY DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        ARCHIVE DESTINATION "${CMAKE_INSTALL_LIBDIR}"
        RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}"
        INCLUDES DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}")

    foreach(include_root IN LISTS include_roots)
        install(DIRECTORY "${include_root}/"
            DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}"
            FILES_MATCHING PATTERN "*.hpp" PATTERN "*.h")
    endforeach()

    install(EXPORT SushiRuntimeTargets
        FILE SushiRuntimeTargets.cmake
        NAMESPACE SushiRuntime::
        DESTINATION "${SR_INSTALL_CMAKEDIR}")

    # The same targets, usable from a build tree without installing.
    export(EXPORT SushiRuntimeTargets
        FILE "${PROJECT_BINARY_DIR}/SushiRuntimeTargets.cmake"
        NAMESPACE SushiRuntime::)

    include(CMakePackageConfigHelpers)

    configure_package_config_file(
        "${SR_CMAKE_DIR}/SushiRuntimeConfig.cmake.in"
        "${PROJECT_BINARY_DIR}/SushiRuntimeConfig.cmake"
        INSTALL_DESTINATION "${SR_INSTALL_CMAKEDIR}"
    )

    # The SYCL toolchain the library was built for, as a file the package config includes.
    configure_file(
        "${SR_CMAKE_DIR}/SushiRuntimeSycl.cmake.in"
        "${PROJECT_BINARY_DIR}/SushiRuntimeSycl.cmake"
        @ONLY)

    # SameMinorVersion: the project is pre-1.0 and its API is not frozen, so a
    # consumer asking for 0.2 must not be handed 0.3. Revisit at the v1.0.0 freeze,
    # where SameMajorVersion becomes the honest compatibility statement.
    write_basic_package_version_file(
        "${PROJECT_BINARY_DIR}/SushiRuntimeConfigVersion.cmake"
        VERSION ${PROJECT_VERSION}
        COMPATIBILITY SameMinorVersion
    )

    install(FILES
        "${PROJECT_BINARY_DIR}/SushiRuntimeConfig.cmake"
        "${PROJECT_BINARY_DIR}/SushiRuntimeConfigVersion.cmake"
        "${PROJECT_BINARY_DIR}/SushiRuntimeSycl.cmake"
        DESTINATION "${SR_INSTALL_CMAKEDIR}"
    )

    # The third-party libraries an installed consumer loads at run time. Called after
    # the export rules so the package is described before its dependencies are added
    # to it.
    sushiruntime_install_runtime_dependencies()
endfunction()

# Installs the package when SR_INSTALL is on, and cuts its archive when this is the top-level
# project; a parent project packages itself. Call it after add_subdirectory(modules).
function(sushiruntime_add_install_rules)
    if(NOT SR_INSTALL)
        return()
    endif()
    sushiruntime_install_package()
    if(SR_IS_TOP_LEVEL)
        include("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/SushiRuntimePackaging.cmake")
    endif()
endfunction()
