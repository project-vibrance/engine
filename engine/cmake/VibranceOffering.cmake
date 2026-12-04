function(vibrance_add_offering target)
    cmake_parse_arguments(PARSE_ARGV 1 OFFERING "BUNDLED" "MODE" "SOURCES")
    if(OFFERING_UNPARSED_ARGUMENTS OR OFFERING_KEYWORDS_MISSING_VALUES OR NOT OFFERING_SOURCES OR
       NOT OFFERING_MODE MATCHES "^(STANDALONE|SHARED)$" OR
       (OFFERING_BUNDLED AND NOT OFFERING_MODE STREQUAL "SHARED"))
        message(FATAL_ERROR "Usage: vibrance_add_offering(target MODE STANDALONE|SHARED [BUNDLED] SOURCES source ...)")
    endif()

    if(OFFERING_MODE STREQUAL "STANDALONE")
        add_executable(${target} ${OFFERING_SOURCES})
        target_compile_definitions(${target} PRIVATE VIBRANCE_OFFERING_STANDALONE=1)
    else()
        add_library(${target} SHARED ${OFFERING_SOURCES})
        set_target_properties(${target} PROPERTIES PREFIX ""
            C_VISIBILITY_PRESET hidden CXX_VISIBILITY_PRESET hidden)
        if(NOT OFFERING_BUNDLED)
            set_target_properties(${target} PROPERTIES SUFFIX ".vibrance${CMAKE_SHARED_LIBRARY_SUFFIX}")
        endif()
    endif()
    target_link_libraries(${target} PRIVATE vibrance::offering_sdk)
endfunction()
