# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0




if(READOBJ)
    set(import_tool "${READOBJ}" --coff-imports)
elseif(EXPECT_DELAYED)
    find_program(DUMPBIN NAMES dumpbin REQUIRED)
    set(import_tool "${DUMPBIN}" /IMPORTS)
else()
    set(import_tool "${OBJDUMP}" -p)
endif()
execute_process(
    COMMAND ${import_tool} "${ENGINE_BINARY}"
    RESULT_VARIABLE result
    OUTPUT_VARIABLE imports
    ERROR_VARIABLE diagnostic)
if(NOT result EQUAL 0)
    message(FATAL_ERROR "Cannot inspect engine DLL imports: ${diagnostic}")
endif()
if(NOT imports MATCHES "vulkan-1[.]dll")
    message(FATAL_ERROR "The import check did not find the Vulkan loader dependency.")
endif()
if(EXPECT_DELAYED)
    if(READOBJ AND (NOT imports MATCHES "DelayImport [{][\r\n ]+Name: vulkan-1[.]dll" OR
                   imports MATCHES "[\r\n ]Import [{][\r\n ]+Name: vulkan-1[.]dll"))
        message(FATAL_ERROR "The Vulkan loader must be delay-loaded on Windows.")
    elseif(NOT READOBJ AND NOT imports MATCHES "[Dd]elay load imports")
        message(FATAL_ERROR "The Vulkan loader must be delay-loaded on Windows.")
    endif()
endif()
foreach(symbol vkGetDeviceBufferMemoryRequirements vkGetDeviceImageMemoryRequirements)
    if(imports MATCHES "${symbol}")
        message(FATAL_ERROR
            "${ENGINE_BINARY} imports Vulkan 1.3 function ${symbol}; "
            "Windows will reject this engine on a Vulkan 1.2 loader before startup.")
    endif()
endforeach()
