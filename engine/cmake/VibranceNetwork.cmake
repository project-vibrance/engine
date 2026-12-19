# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

function(vibrance_enable_https)
    if(TARGET vibrance::https)
        return()
    endif()
    add_library(vibrance_sdk_https STATIC "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/https.cpp")
    add_library(vibrance::https ALIAS vibrance_sdk_https)
    target_compile_features(vibrance_sdk_https PUBLIC cxx_std_20)
    set_target_properties(vibrance_sdk_https PROPERTIES POSITION_INDEPENDENT_CODE ON)
    target_link_libraries(vibrance_sdk_https PUBLIC vibrance::appmodule_sdk)
    if(WIN32)
        target_link_libraries(vibrance_sdk_https PRIVATE winhttp)
    else()
        find_package(CURL REQUIRED)
        target_link_libraries(vibrance_sdk_https PRIVATE CURL::libcurl)
    endif()
endfunction()
