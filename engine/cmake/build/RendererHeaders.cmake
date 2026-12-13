# Copyright 2026 59xa
# SPDX-License-Identifier: Apache-2.0

set(_renderer_compat_include "${ENGINE_GENERATED_DIR}/compat-include")
set(_renderer_compat_headers "${_renderer_compat_include}/vibranceUI/renderer")
set(_renderer_common_headers
    content_size.h deferred_media_loader.h dispatch_bounds.h font_atlas.h font_file.h
    media2d.h present_mode.h render_types.h renderer2d_components.h viewport_fade.h)
set(_renderer_vulkan_headers
    buffer.h command.h descriptors.h device.h frame.h instance.h renderer2d.h
    renderer3d.h shader.h swapchain.h synchronisation.h)

foreach(backend IN ITEMS common vulkan)
    foreach(header IN LISTS _renderer_${backend}_headers)
        file(CONFIGURE OUTPUT "${_renderer_compat_headers}/${header}"
            CONTENT "#pragma once\n#include <vibranceUI/renderer/${backend}/${header}>\n" @ONLY)
    endforeach()
endforeach()

file(CONFIGURE OUTPUT "${_renderer_compat_headers}/detail/scene_recording_state.h"
    CONTENT "#pragma once\n#include <vibranceUI/renderer/common/detail/scene_recording_state.h>\n" @ONLY)
file(CONFIGURE OUTPUT "${_renderer_compat_headers}/image.h" CONTENT [=[
#pragma once
#if defined(__APPLE__)
#include <vibranceUI/renderer/metal/resources.h>
#else
#include <vibranceUI/renderer/vulkan/image.h>
#endif
]=] @ONLY)

target_include_directories(vibrance_engine PUBLIC "$<BUILD_INTERFACE:${_renderer_compat_include}>")
install(DIRECTORY "${_renderer_compat_headers}/"
    DESTINATION "${CMAKE_INSTALL_INCLUDEDIR}/vibranceUI/renderer")
