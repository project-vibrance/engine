# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

if(DEFINED GLFW_PATH AND GLFW_PATH)
    if(NOT EXISTS "${GLFW_PATH}")
        message(STATUS "Ignoring GLFW_PATH '${GLFW_PATH}' because it does not exist.")
        unset(GLFW_PATH)
    endif()
endif()

if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    option(VIBRANCE_USE_SYSTEM_GLFW "Use the installed GLFW instead of building GLFW with the Vibrance patches" OFF)
    if(NOT GLFW_PATH AND NOT VIBRANCE_USE_SYSTEM_GLFW)
        include(FetchContent)
        FetchContent_Declare(vibrance_glfw
            URL https://codeload.github.com/glfw/glfw/tar.gz/refs/tags/3.4
            URL_HASH SHA256=c038d34200234d071fae9345bc455e4a8f2f544ab60150765d7704e08f3dac01
            SOURCE_SUBDIR vibrance)
        FetchContent_MakeAvailable(vibrance_glfw)
        set(GLFW_PATH "${vibrance_glfw_SOURCE_DIR}")
    endif()
endif()

if(GLFW_PATH)
    set(GLFW_INCLUDE_DIRS "${GLFW_PATH}/include")
    if(UNIX AND NOT APPLE AND EXISTS "${GLFW_PATH}/src/x11_window.c")
        include("${CMAKE_CURRENT_LIST_DIR}/GlfwX11Alpha.cmake")
        vibrance_build_glfw("${GLFW_PATH}")
        set(GLFW_LIBRARIES glfw)
        set(VIBRANCE_BUNDLED_GLFW TRUE)
    elseif((APPLE OR (WIN32 AND VIBRANCE_WINDOWS_ARCHITECTURE STREQUAL "arm64")) AND
       EXISTS "${GLFW_PATH}/CMakeLists.txt")
        set(GLFW_BUILD_DOCS OFF CACHE BOOL "" FORCE)
        set(GLFW_BUILD_EXAMPLES OFF CACHE BOOL "" FORCE)
        set(GLFW_BUILD_TESTS OFF CACHE BOOL "" FORCE)
        set(GLFW_INSTALL OFF CACHE BOOL "" FORCE)
        add_subdirectory(
            "${GLFW_PATH}"
            "${CMAKE_BINARY_DIR}/external/glfw"
            EXCLUDE_FROM_ALL)
        set(GLFW_LIBRARIES glfw)
    elseif(MSVC)
        set(_GLFW_LIBRARY_HINTS "${GLFW_PATH}/lib-vc2022" "${GLFW_PATH}/build/src")
        find_library(GLFW_LIBRARIES NAMES glfw3 glfw HINTS ${_GLFW_LIBRARY_HINTS} REQUIRED)
    else()
        set(_GLFW_LIBRARY_HINTS "${GLFW_PATH}/lib" "${GLFW_PATH}/build/src")
        find_library(GLFW_LIBRARIES NAMES glfw3 glfw HINTS ${_GLFW_LIBRARY_HINTS} REQUIRED)
    endif()
else()
    find_package(glfw3 3.3 REQUIRED)
    if(TARGET glfw)
        set(GLFW_LIBRARIES glfw)
        get_target_property(GLFW_INCLUDE_DIRS glfw INTERFACE_INCLUDE_DIRECTORIES)
    elseif(TARGET glfw3::glfw)
        set(GLFW_LIBRARIES glfw3::glfw)
        get_target_property(GLFW_INCLUDE_DIRS glfw3::glfw INTERFACE_INCLUDE_DIRECTORIES)
    endif()
endif()
