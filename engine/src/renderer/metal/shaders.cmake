# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

vibrance_require_shader_snapshot(metal)
option(VIBRANCE_METAL_OFFLINE_SHADERS "Build an embedded Metal library when the Xcode toolchain is available" ON)
set(_metal_offline FALSE)
if(VIBRANCE_METAL_OFFLINE_SHADERS)
    find_program(VIBRANCE_XCRUN NAMES xcrun)
    if(VIBRANCE_XCRUN)
        execute_process(COMMAND "${VIBRANCE_XCRUN}" -sdk macosx metal --version
            RESULT_VARIABLE _metal_toolchain OUTPUT_QUIET ERROR_QUIET)
        if(_metal_toolchain STREQUAL "0")
            set(_metal_offline TRUE)
        endif()
    endif()
endif()

set(METAL_SHADER_CPP "${ENGINE_GENERATED_DIR}/metal_shaders.cpp")
set(METAL_SHADER_SOURCES "${METAL_SHADER_CPP}")
set(_metal_embedded "// Copyright 2026 59xa\n// SPDX-License-Identifier: Apache-2.0\n\n#include <string_view>\n#include <stdexcept>\nstd::string_view vibrance_metal_shader(std::string_view name) {\n")
file(GLOB _metal_overrides CONFIGURE_DEPENDS "${VIBRANCE_SHADER_ROOT}/platform/macos/*.metal")
file(MAKE_DIRECTORY "${ENGINE_GENERATED_DIR}/metal")
foreach(entry IN LISTS VIBRANCE_SHADER_ENTRIES)
    vibrance_shader_fields("${entry}")
    if(NOT shader_targets MATCHES "(^|,)metal(,|$)")
        continue()
    endif()
    string(REPLACE "." "_" name "${shader_name}")
    set(source "${VIBRANCE_SHADER_ROOT}/generated/metal/${name}.metal")
    set(override "${VIBRANCE_SHADER_ROOT}/platform/macos/${name}.metal")
    if(override IN_LIST _metal_overrides)
        set(source "${override}")
    endif()
    set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${source}")
    file(READ "${source}" contents)
    string(APPEND _metal_embedded "if (name == \"${name}\") return R\"MSL(${contents})MSL\";\n")
    if(_metal_offline)
        set(air "${ENGINE_GENERATED_DIR}/metal/${name}.air")
        add_custom_command(OUTPUT "${air}"
            COMMAND "${VIBRANCE_XCRUN}" -sdk macosx metal -std=metal3.0
                "-mmacos-version-min=${CMAKE_OSX_DEPLOYMENT_TARGET}"
                -O2 -c "${source}" -o "${air}"
            DEPENDS "${source}" "${CMAKE_CURRENT_LIST_FILE}"
            COMMENT "Compiling ${name} to Metal IR"
            VERBATIM)
        list(APPEND _metal_air "${air}")
    endif()
endforeach()
string(APPEND _metal_embedded "throw std::runtime_error(\"Unknown Metal shader\");\n}\n")
file(CONFIGURE OUTPUT "${METAL_SHADER_CPP}" CONTENT "${_metal_embedded}" @ONLY)

if(_metal_offline)
    set(METAL_SHADER_DEFINITIONS VIBRANCE_EMBEDDED_METALLIB)
    set(library "${ENGINE_GENERATED_DIR}/metal/vibrance.metallib")
    set(manifest "${ENGINE_GENERATED_DIR}/metal/manifest")
    set(asset "${ENGINE_GENERATED_DIR}/metal_library.cpp")
    set(header "${ENGINE_GENERATED_DIR}/metal_library.h")
    file(CONFIGURE OUTPUT "${manifest}" CONTENT "scene|${library}\n")
    file(CONFIGURE OUTPUT "${header}" CONTENT [[
#pragma once
#include <cstddef>
#include <span>
#include <string_view>
std::span<const std::byte> vibrance_embedded_shader_metallib(std::string_view fileName);
]])
    add_custom_command(OUTPUT "${library}"
        COMMAND "${VIBRANCE_XCRUN}" -sdk macosx metallib ${_metal_air} -o "${library}"
        DEPENDS ${_metal_air} "${CMAKE_CURRENT_LIST_FILE}"
        VERBATIM)
    add_custom_command(OUTPUT "${asset}"
        COMMAND "${CMAKE_COMMAND}" "-DMANIFEST=${manifest}" "-DOUTPUT=${asset}"
            -DHEADER=metal_library.h -DFUNCTION_NAME=vibrance_embedded_shader_metallib
            -P "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShaders.cmake"
        DEPENDS "${library}" "${manifest}" "${CMAKE_CURRENT_SOURCE_DIR}/cmake/EmbedShaders.cmake"
        VERBATIM)
    add_custom_target(vibrance_metal_library DEPENDS "${asset}")
    list(APPEND METAL_SHADER_SOURCES "${asset}")
endif()
list(APPEND ENGINE_SOURCES ${METAL_SHADER_SOURCES})
