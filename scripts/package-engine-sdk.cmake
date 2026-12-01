# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28)

set(config "${SDK_BUILD_DIR}/CPackConfig.cmake")
include("${config}")
set(extension tar.gz)
if(CPACK_GENERATOR STREQUAL "ZIP")
    set(extension zip)
endif()

set(archive "${CPACK_PACKAGE_FILE_NAME}.${extension}")
string(RANDOM LENGTH 12 suffix)
set(staging "${CPACK_PACKAGE_DIRECTORY}/.package-${suffix}")
file(MAKE_DIRECTORY "${staging}")
execute_process(
    COMMAND "${CMAKE_CPACK_COMMAND}" --config "${config}" -C "${SDK_CONFIGURATION}" -B "${staging}"
    RESULT_VARIABLE result)
if(result STREQUAL "0")
    file(RENAME "${staging}/${archive}" "${CPACK_PACKAGE_DIRECTORY}/${archive}" RESULT result)
endif()
file(REMOVE_RECURSE "${staging}")
if(NOT result STREQUAL "0")
    message(FATAL_ERROR "Could not package the engine SDK (${result}).")
endif()
message(STATUS "Packaged engine SDK at ${CPACK_PACKAGE_DIRECTORY}/${archive}")
