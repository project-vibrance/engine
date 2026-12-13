# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

find_program(VIBRANCE_SPIRV_CROSS NAMES spirv-cross
    HINTS "$ENV{VULKAN_SDK}/Bin" "${VULKAN_SDK_PATH}/Bin"
    NO_CMAKE_FIND_ROOT_PATH REQUIRED)
find_program(VIBRANCE_DXC NAMES dxc
    HINTS "$ENV{VULKAN_SDK}/Bin" "${VULKAN_SDK_PATH}/Bin"
    NO_CMAKE_FIND_ROOT_PATH REQUIRED)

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

function(vibrance_add_dxil SHADER_NAME PROFILE SOURCE)
    set(output "${DXIL_DIR}/${SHADER_NAME}.dxil")
    if(SOURCE MATCHES "\\.(comp|vert|frag)$")
        set(hlsl "${DXIL_DIR}/${SHADER_NAME}.hlsl")
        set(spirv "${DXIL_DIR}/${SHADER_NAME}.spv")
        add_custom_command(OUTPUT "${hlsl}" BYPRODUCTS "${spirv}"
            COMMAND "${GLSLC_EXECUTABLE}" --target-env=vulkan1.2 -O
                -DVIBRANCE_VULKAN_SAMPLE_LOOPS=1 -DVIBRANCE_DIRECTX12=1 ${ARGN} "${SOURCE}" -o "${spirv}"
            COMMAND "${VIBRANCE_SPIRV_CROSS}" "${spirv}" --hlsl --shader-model 51 --output "${hlsl}"
            COMMAND "${CMAKE_COMMAND}" "-DSHADER=${hlsl}"
                -P "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/BindWorkgroups.cmake"
            DEPENDS "${SOURCE}" ${LIQUID_SHADER_INCLUDES} "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
                "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/BindWorkgroups.cmake"
            VERBATIM)
        set(SOURCE "${hlsl}")
    endif()
    add_custom_command(OUTPUT "${output}"
        COMMAND "${VIBRANCE_DXC}" -T "${PROFILE}" -E main -O3 -Qstrip_debug -Qstrip_reflect
            -Fo "${output}" "${SOURCE}"
        DEPENDS "${SOURCE}" "${CMAKE_CURRENT_FUNCTION_LIST_FILE}"
        COMMENT "Compiling ${SHADER_NAME} to DXIL"
        VERBATIM)
    set(DXIL_BINARIES ${DXIL_BINARIES} "${output}" PARENT_SCOPE)
    set(DXIL_ENTRIES "${DXIL_ENTRIES}${SHADER_NAME}|${output}\n" PARENT_SCOPE)
endfunction()

foreach(shader IN ITEMS clear_screen shape_2d shadow_2d blur_2d text_msdf media_2d composite_2d hosted_3d_composite)
    vibrance_add_dxil("${shader}.comp" cs_6_0 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/${shader}.comp")
endforeach()
vibrance_add_dxil(text_msdf_batch.comp cs_6_0 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/text_msdf.comp" -DVIBRANCE_TEXT_BATCH=1)
vibrance_add_dxil(model_3d.vert vs_6_0 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/model_3d.vert")
vibrance_add_dxil(model_3d.frag ps_6_0 "${CMAKE_CURRENT_SOURCE_DIR}/shaders/model_3d.frag")
vibrance_add_dxil(present.vert vs_6_0 "${CMAKE_CURRENT_LIST_DIR}/present.vert.hlsl")
vibrance_add_dxil(present.frag ps_6_0 "${CMAKE_CURRENT_LIST_DIR}/present.frag.hlsl")

file(CONFIGURE OUTPUT "${DXIL_MANIFEST}" CONTENT "${DXIL_ENTRIES}")
add_custom_command(OUTPUT "${DXIL_CPP}"
    COMMAND "${CMAKE_COMMAND}" "-DMANIFEST=${DXIL_MANIFEST}" "-DOUTPUT=${DXIL_CPP}"
        -DHEADER=directx12_shaders.h -DFUNCTION_NAME=vibrance_embedded_shader_dxil
        -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShaders.cmake"
    DEPENDS ${DXIL_BINARIES} "${DXIL_MANIFEST}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShaders.cmake"
    VERBATIM)
list(APPEND ENGINE_SOURCES "${DXIL_CPP}")
