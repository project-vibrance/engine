// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <vibranceUI/glfw/panel_window.h>
#include <functional>
#include <string_view>

class VIBRANCE_ENGINE_API GlfwPanelWindowScaling
{
public:
    using MonitorScale = std::function<float(std::string_view)>;

    explicit GlfwPanelWindowScaling(float base = 1.0f, glm::ivec2 design = { 1, 1 },
        glm::ivec2 workAreaInset = { 12, 12 }, float maximum = 5.0f);
    float scale() const { return fittedScale; }
    void update(GlfwPanelWindowHost& host, const MonitorScale& monitorScale = {});

private:
    float baseScale;
    glm::ivec2 designSize;
    glm::ivec2 inset;
    float maximumScale;
    float fittedScale;
    std::vector<GlfwMonitorInfo> monitors;
    GLFWwindow* lastWindow = nullptr;
    glm::ivec4 lastFrame {};
    double nextMonitorSample = 0.0;
};
