# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0


set(VIBRANCE_SHADER_ROOT "${CMAKE_CURRENT_SOURCE_DIR}/shaders")
set(VIBRANCE_SHADER_PASSES "${VIBRANCE_SHADER_ROOT}/passes.txt")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${VIBRANCE_SHADER_PASSES}")
file(STRINGS "${VIBRANCE_SHADER_PASSES}" VIBRANCE_SHADER_ENTRIES)
file(GLOB VIBRANCE_SHADER_HEADERS CONFIGURE_DEPENDS "${VIBRANCE_SHADER_ROOT}/common/*.hlsli")
list(APPEND VIBRANCE_SHADER_HEADERS
    "${CMAKE_CURRENT_SOURCE_DIR}/include/vibranceUI/graphics/liquid_glass.hlsli")
set(VIBRANCE_SHADER_FLAGS -HV 2021 -E main
    -I "${VIBRANCE_SHADER_ROOT}" -I "${CMAKE_CURRENT_SOURCE_DIR}/include")
find_program(VIBRANCE_DXC NAMES dxc
    HINTS "${VULKAN_SDK_PATH}/Bin" "$ENV{VULKAN_SDK}/Bin"
          "${VULKAN_SDK_PATH}/bin" "$ENV{VULKAN_SDK}/bin"
    NO_CMAKE_FIND_ROOT_PATH)

function(vibrance_require_shader_snapshot kind)
    set(files "${VIBRANCE_SHADER_PASSES}" ${VIBRANCE_SHADER_HEADERS})
    foreach(entry IN LISTS VIBRANCE_SHADER_ENTRIES)
        string(REPLACE "|" ";" fields "${entry}")
        list(GET fields 1 source)
        list(GET fields 3 targets)
        if(targets MATCHES "(^|,)${kind}(,|$)")
            list(APPEND files "${VIBRANCE_SHADER_ROOT}/${source}")
        endif()
    endforeach()
    list(REMOVE_DUPLICATES files)
    list(SORT files)
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS ${files})
    set(digests "")
    foreach(file IN LISTS files)
        file(READ "${file}" contents)
        string(REPLACE "\r\n" "\n" contents "${contents}")
        string(SHA256 digest "${contents}")
        string(APPEND digests "${digest}\n")
    endforeach()
    string(SHA256 actual "${digests}")
    file(READ "${VIBRANCE_SHADER_ROOT}/generated/${kind}.sha256" expected)
    string(STRIP "${expected}" expected)
    if(NOT actual STREQUAL expected)
        message(FATAL_ERROR
            "The bundled ${kind} shaders are out of date. Run scripts/generate_shader_assets.py --target ${kind} with DXC.")
    endif()
endfunction()

macro(vibrance_shader_fields entry)
    string(REPLACE "|" ";" shader_fields "${entry}")
    list(GET shader_fields 0 shader_name)
    list(GET shader_fields 1 shader_source)
    list(GET shader_fields 2 shader_profile)
    list(GET shader_fields 3 shader_targets)
    list(GET shader_fields 4 shader_defines)
    string(REPLACE "," ";" shader_defines "${shader_defines}")
    list(TRANSFORM shader_defines PREPEND "-D")
    set(shader_source "${VIBRANCE_SHADER_ROOT}/${shader_source}")
endmacro()
