# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

set(DXIL_DIR "${ENGINE_GENERATED_DIR}/dxil")
file(MAKE_DIRECTORY "${DXIL_DIR}")
set(DXIL_HEADER "${ENGINE_GENERATED_DIR}/directx12_shaders.h")
set(DXIL_MANIFEST "${DXIL_DIR}/manifest")
set(DXIL_CPP "${ENGINE_GENERATED_DIR}/directx12_shaders.cpp")
file(CONFIGURE OUTPUT "${DXIL_HEADER}" CONTENT [[
#pragma once
#include <cstddef>
#include <span>
#include <string_view>
std::span<const std::byte> vibrance_embedded_shader_dxil(std::string_view fileName);
]])


foreach(entry IN LISTS VIBRANCE_SHADER_ENTRIES)
    vibrance_shader_fields("${entry}")
    if(NOT shader_targets MATCHES "(^|,)dxil(,|$)")
        continue()
    endif()
    set(output "${DXIL_DIR}/${shader_name}.dxil")
    add_custom_command(OUTPUT "${output}"
        COMMAND "${VIBRANCE_DXC}" ${VIBRANCE_SHADER_FLAGS} -T "${shader_profile}" -O3
            -DVIBRANCE_DIRECTX12=1 -DVIBRANCE_VULKAN_SAMPLE_LOOPS=1 ${shader_defines}
            -Qstrip_debug -Qstrip_reflect -Fo "${output}" "${shader_source}"
        DEPENDS "${shader_source}" "${VIBRANCE_SHADER_PASSES}" ${VIBRANCE_SHADER_HEADERS}
            "${CMAKE_CURRENT_LIST_FILE}" "${CMAKE_CURRENT_LIST_DIR}/../../../cmake/ShaderBuild.cmake"
        COMMENT "Compiling ${shader_name} to DXIL"
        VERBATIM)
    list(APPEND DXIL_BINARIES "${output}")
    string(APPEND DXIL_ENTRIES "${shader_name}|${output}\n")
endforeach()

file(CONFIGURE OUTPUT "${DXIL_MANIFEST}" CONTENT "${DXIL_ENTRIES}")
add_custom_command(OUTPUT "${DXIL_CPP}"
    COMMAND "${CMAKE_COMMAND}" "-DMANIFEST=${DXIL_MANIFEST}" "-DOUTPUT=${DXIL_CPP}"
        -DHEADER=directx12_shaders.h -DFUNCTION_NAME=vibrance_embedded_shader_dxil
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShaders.cmake"
    DEPENDS ${DXIL_BINARIES} "${DXIL_MANIFEST}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShaders.cmake"
    VERBATIM)
list(APPEND ENGINE_SOURCES "${DXIL_CPP}")
