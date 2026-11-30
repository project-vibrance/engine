# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

include("${VIBRANCE_ARM64_BASE_TOOLCHAIN}")

list(APPEND CMAKE_TRY_COMPILE_PLATFORM_VARIABLES
    VIBRANCE_ARM64_BASE_TOOLCHAIN VIBRANCE_ARM64_ENGINE_SDK)
list(PREPEND CMAKE_FIND_ROOT_PATH "${VIBRANCE_ARM64_ENGINE_SDK}")
foreach(_vibrance_library_dir IN ITEMS lib lib64)
    if(IS_DIRECTORY "${VIBRANCE_ARM64_ENGINE_SDK}/${_vibrance_library_dir}")
        string(PREPEND CMAKE_EXE_LINKER_FLAGS_INIT
            "-Wl,-rpath-link,\"${VIBRANCE_ARM64_ENGINE_SDK}/${_vibrance_library_dir}\" ")
    endif()
endforeach()
