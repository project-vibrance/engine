// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <vibranceUI/export.h>

#include <glm/vec4.hpp>

struct GLFWwindow;

enum class MacOSGlassStyle
{
    eClear,
    eRegular
};

struct MacOSGlassShape
{
    float squircleAmount = 0.0f;
    float squirclePower = 4.0f;
    float notchAmount = 0.0f;
    float notchDepth = 0.0f;
    bool notched = false;
    float stretchIntensity = 0.0f;
};

class VIBRANCE_ENGINE_API MacOSAutoreleaseFrame
{
public:
    MacOSAutoreleaseFrame();
    ~MacOSAutoreleaseFrame();
    MacOSAutoreleaseFrame(const MacOSAutoreleaseFrame&) = delete;
    MacOSAutoreleaseFrame& operator=(const MacOSAutoreleaseFrame&) = delete;

private:
    void* pool_ = nullptr;
};

VIBRANCE_ENGINE_API void macos_install_window_glass(GLFWwindow* window, MacOSGlassStyle style);
VIBRANCE_ENGINE_API void macos_set_window_theme(GLFWwindow* window, bool dark);
VIBRANCE_ENGINE_API void macos_set_window_glass_tint(GLFWwindow* window, glm::vec4 colour);
VIBRANCE_ENGINE_API void macos_update_window_glass(
    GLFWwindow* window, glm::vec4 framebufferRect, float cornerRadius,
    MacOSGlassShape shape = {});
VIBRANCE_ENGINE_API void macos_begin_window_glass_frame(GLFWwindow* window);
VIBRANCE_ENGINE_API void macos_prepare_window_glass_presentation(GLFWwindow* window);
VIBRANCE_ENGINE_API void macos_end_window_glass_frame(GLFWwindow* window);
VIBRANCE_ENGINE_API void macos_begin_glass_batch();
VIBRANCE_ENGINE_API void macos_end_glass_batch();
VIBRANCE_ENGINE_API void macos_remove_window_glass(GLFWwindow* window);
