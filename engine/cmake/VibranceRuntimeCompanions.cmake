# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

cmake_minimum_required(VERSION 3.28)

file(MAKE_DIRECTORY "${VIBRANCE_RUNTIME_DIRECTORY}")
file(REAL_PATH "${VIBRANCE_RUNTIME_DIRECTORY}" runtime_directory)
string(SHA256 lock_name "${runtime_directory}")
file(LOCK "${VIBRANCE_RUNTIME_LOCK_ROOT}/${lock_name}.lock" GUARD PROCESS)

execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different
    ${VIBRANCE_RUNTIME_FILES} "${runtime_directory}" COMMAND_ERROR_IS_FATAL ANY)
if(VIBRANCE_ENGINE_SONAME)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${VIBRANCE_ENGINE_FILE}" "${runtime_directory}/${VIBRANCE_ENGINE_SONAME}"
        COMMAND_ERROR_IS_FATAL ANY)
endif()
if(VIBRANCE_GLFW_FILE)
    execute_process(COMMAND "${CMAKE_COMMAND}" -E copy_if_different
        "${VIBRANCE_GLFW_FILE}" "${runtime_directory}/${VIBRANCE_GLFW_SONAME}"
        COMMAND_ERROR_IS_FATAL ANY)
endif()
if(VIBRANCE_MEDIAREMOTE_FRAMEWORK)
    execute_process(COMMAND /usr/bin/ditto "${VIBRANCE_MEDIAREMOTE_FRAMEWORK}"
        "${runtime_directory}/VibranceMediaRemoteAdapter.framework" COMMAND_ERROR_IS_FATAL ANY)
endif()
if(VIBRANCE_LOCKED_RUNTIME)
    include("${CMAKE_CURRENT_LIST_DIR}/VibranceLockedRuntime.cmake")
    vibrance_copy_locked_runtime("${VIBRANCE_LOCKED_RUNTIME}"
        "${runtime_directory}/vibrance_liquid_dwm_extension.dll")
endif()
