// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/display/panel_scaling.h>
#include <vibranceUI/glfw/panel_window_scaling.h>
#include <algorithm>
#include <cmath>
#include "window_monitor.h"
#include <utility>

GlfwPanelWindowScaling::GlfwPanelWindowScaling(float base, glm::ivec2 design, glm::ivec2 workAreaInset, float maximum)
    : baseScale(base), designSize(design), inset(workAreaInset), maximumScale(std::max(0.1f, maximum)), fittedScale(base) {}

void GlfwPanelWindowScaling::update(GlfwPanelWindowHost& host, const MonitorScale& monitorScale)
{
    if (host.is_closing() || (host.panel() && host.panel()->has_pointer_capture())) return;
    auto* window = host.window();
    glm::ivec4 frame {};
    if (window)
    {
        glfw_window_position(window, frame.x, frame.y);
        glfw_window_size(window, frame.z, frame.w);
    }
    const double now = glfw_time_seconds();
    if (monitors.empty() || window != lastWindow || frame != lastFrame || now >= nextMonitorSample)
    {
        monitors = glfw_connected_monitors();
        nextMonitorSample = now + 1.0;
        lastWindow = window;
        lastFrame = frame;
    }
    auto positioning = host.options().positioning.value_or(GlfwWindowPositionOptions {});
    if (window)
    {
        positioning.monitorId.clear();
        positioning.referencePoint = glm::ivec2(frame) + glm::ivec2(frame.z, frame.w) / 2;
    }
    const auto* selected = vibrance::detail::window_position_monitor(monitors, positioning);
    const auto monitorId = selected ? std::string_view(selected->id) : std::string_view {};
    const float preferred = monitorScale ? monitorScale(monitorId) : 1.0f;
    const float requested = std::clamp(baseScale * (std::isfinite(preferred) ? preferred : 1.0f), 0.1f, maximumScale);
    const float target = selected ? fit_panel_scale(requested,
        glm::max(selected->workSize - inset * 2, glm::ivec2(1)), designSize) : requested;
    const glm::ivec2 size { scaled_panel_extent(designSize.x, target), scaled_panel_extent(designSize.y, target) };
    if (!window)
    {
        fittedScale = target;
        auto options = host.options();
        if (options.width == size.x && options.height == size.y) return;
        options.width = size.x;
        options.height = size.y;
        host.set_options(std::move(options));
        return;
    }
    const bool initialSizeMismatch = !host.panel() && glm::ivec2(frame.z, frame.w) != size;
    if (std::abs(target - fittedScale) < 0.0001f && !initialSizeMismatch) return;
    fittedScale = target;
    GlfwWindowPlacement placement;
    placement.position = glm::ivec2(frame) + (glm::ivec2(frame.z, frame.w) - size) / 2;
    placement.size = size;
    placement.decorated = host.options().decorated;
    placement.alwaysOnTop = host.options().alwaysOnTop;
    if (selected)
    {
        const auto first = selected->workPosition + inset;
        placement.position = glm::clamp(placement.position, first,
            first + glm::max(selected->workSize - inset * 2 - size, glm::ivec2(0)));
    }
    apply_glfw_window_placement(window, placement);
    if (host.panel()) host.panel()->set_ui_scale(target);
}
