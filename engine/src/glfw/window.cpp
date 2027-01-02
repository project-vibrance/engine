// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/glfw/window.h>
#include <vibranceUI/glfw/pointer_position.h>
#include <vibranceUI/core/logger.h>
#include <vibranceUI/ui/controls.h>
#include <vibranceUI/ui/liquid_controls.h>
#include "cursor_macos.h"
#include "window_engine.h"
#include "window_monitor.h"
#if defined(__unix__) && !defined(__APPLE__)
#include "../platform/unix/window_metadata.h"
#endif
#include <algorithm>
#include <cmath>
#include <exception>
#include <limits>
#include <sstream>
#include <unordered_map>
#include <utility>

#if defined(_WIN32)
#define GLFW_EXPOSE_NATIVE_WIN32
#include <GLFW/glfw3native.h>
#include <objbase.h>
#include <shobjidl.h>
#include "../platform/win32/glfw_event_wait.h"
#include "../platform/win32/monitor_names.h"
#include "../platform/win32/renderer_recovery.h"
#include <vibranceUI/core/windows_renderer_startup.h>
#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif
#endif

#if defined(__APPLE__)
void glfw_macos_refresh_application_presence();
void glfw_macos_forget_window(GLFWwindow* window);
bool glfw_macos_native_window_drag_active();
#endif

namespace
{
    std::unordered_map<GLFWwindow*, GlfwPointerPositionQuery> pointerPositionQueries;

    bool glfw_controls_window_placement()
    {
#if defined(__unix__) && !defined(__APPLE__) && defined(GLFW_PLATFORM_WAYLAND)
        return glfwGetPlatform() != GLFW_PLATFORM_WAYLAND;
#else
        return true;
#endif
    }

#if defined(_WIN32) && defined(__MINGW32__)
    thread_local bool createCompositionWindow = false;

    class CompositionWindowCreationScope
    {
    public:
        explicit CompositionWindowCreationScope(bool enabled)
        {
            createCompositionWindow = enabled;
        }

        ~CompositionWindowCreationScope()
        {
            createCompositionWindow = false;
        }
    };
#endif

#if defined(_WIN32)
    std::unordered_map<GLFWmonitor*, std::string> monitorHardwareNames;
    bool monitorNamesDirty = true;
    bool monitorNamesCallbackInstalled = false;
    GLFWmonitorfun previousMonitorCallback = nullptr;

    void monitor_names_changed(GLFWmonitor* monitor, int event)
    {
        monitorHardwareNames.clear();
        monitorNamesDirty = true;
        if (previousMonitorCallback) previousMonitorCallback(monitor, event);
    }

    void refresh_monitor_hardware_names(GLFWmonitor** monitors, int count)
    {
        if (!monitorNamesCallbackInstalled)
        {
            previousMonitorCallback = glfwSetMonitorCallback(monitor_names_changed);
            monitorNamesCallbackInstalled = true;
        }
        if (!monitorNamesDirty && monitorHardwareNames.size() == static_cast<std::size_t>(count) &&
            std::all_of(monitors, monitors + count, [](GLFWmonitor* monitor) {
                return monitorHardwareNames.contains(monitor);
            })) return;
        const auto names = vibrance::win32::active_monitor_hardware_names();
        monitorHardwareNames.clear();
        for (int index = 0; index < count; ++index)
            monitorHardwareNames.emplace(monitors[index], vibrance::win32::hardware_name_for_monitor(
                names, glfwGetWin32Adapter(monitors[index]), glfwGetWin32Monitor(monitors[index])));
        monitorNamesDirty = false;
    }

    void apply_embedded_application_icon(GLFWwindow* window)
    {
        if (!window)
        {
            return;
        }
        HWND nativeWindow = glfwGetWin32Window(window);
        HINSTANCE instance = GetModuleHandleW(nullptr);
        if (!nativeWindow || !instance)
        {
            return;
        }

        const auto load = [instance](int width, int height) {
            return static_cast<HICON>(LoadImageW(
                instance,
                MAKEINTRESOURCEW(1),
                IMAGE_ICON,
                width,
                height,
                LR_SHARED));
        };
        if (HICON large = load(
                GetSystemMetrics(SM_CXICON),
                GetSystemMetrics(SM_CYICON)))
        {
            SendMessageW(
                nativeWindow,
                WM_SETICON,
                ICON_BIG,
                reinterpret_cast<LPARAM>(large));
        }
        if (HICON small = load(
                GetSystemMetrics(SM_CXSMICON),
                GetSystemMetrics(SM_CYSMICON)))
        {
            SendMessageW(
                nativeWindow,
                WM_SETICON,
                ICON_SMALL,
                reinterpret_cast<LPARAM>(small));
        }
    }
#endif

    GLFWmonitor* monitor_for_window(GLFWwindow* window)
    {
        if (!window)
        {
            return nullptr;
        }

        int windowX = 0;
        int windowY = 0;
        int windowWidth = 0;
        int windowHeight = 0;
        if (!glfw_window_position(window, windowX, windowY))
        {
            auto* monitor = glfwGetWindowMonitor(window);
            return monitor ? monitor : glfwGetPrimaryMonitor();
        }
        glfwGetWindowSize(window, &windowWidth, &windowHeight);

        int monitorCount = 0;
        GLFWmonitor** monitors = glfwGetMonitors(&monitorCount);
        GLFWmonitor* bestMonitor = nullptr;
        int bestArea = -1;
        for (int i = 0; monitors && i < monitorCount; ++i)
        {
            int monitorX = 0;
            int monitorY = 0;
            int monitorWidth = 0;
            int monitorHeight = 0;
            glfwGetMonitorWorkarea(
                monitors[i],
                &monitorX,
                &monitorY,
                &monitorWidth,
                &monitorHeight);
            const int overlapWidth = std::max(
                0,
                std::min(windowX + windowWidth, monitorX + monitorWidth) -
                    std::max(windowX, monitorX));
            const int overlapHeight = std::max(
                0,
                std::min(windowY + windowHeight, monitorY + monitorHeight) -
                    std::max(windowY, monitorY));
            const int overlapArea = overlapWidth * overlapHeight;
            if (overlapArea > bestArea)
            {
                bestArea = overlapArea;
                bestMonitor = monitors[i];
            }
        }
        return bestMonitor ? bestMonitor : glfwGetPrimaryMonitor();
    }

    void log_window_features(GLFWwindow* window, const GlfwWindowCreateInfo& createInfo)
    {

        Logger* logger = Logger::fetch_logger();

#ifdef GLFW_TRANSPARENT_FRAMEBUFFER
        if (createInfo.transparentFramebuffer)
        {
            std::stringstream transparencyLine;
            transparencyLine << "GLFW transparent framebuffer attribute is "
                << (glfwGetWindowAttrib(window, GLFW_TRANSPARENT_FRAMEBUFFER) == GLFW_TRUE ? "enabled" : "disabled")
                << ".";
            logger->print(transparencyLine.str());
        }
#else
        if (createInfo.transparentFramebuffer)
        {
            logger->print("GLFW transparent framebuffer hint is not available in this GLFW build.");
        }
#endif
    }
}

#if defined(_WIN32) && defined(__MINGW32__)
namespace
{
    using CreateWindowExWFunction = HWND (WINAPI*)(
        DWORD,
        LPCWSTR,
        LPCWSTR,
        DWORD,
        int,
        int,
        int,
        int,
        HWND,
        HMENU,
        HINSTANCE,
        LPVOID);
}





extern "C" CreateWindowExWFunction __real___imp_CreateWindowExW;

extern "C" HWND WINAPI vibrance_CreateWindowExW(
    DWORD extendedStyle,
    LPCWSTR className,
    LPCWSTR windowName,
    DWORD style,
    int x,
    int y,
    int width,
    int height,
    HWND parent,
    HMENU menu,
    HINSTANCE instance,
    LPVOID parameter)
{
    if (createCompositionWindow && parent == nullptr)
    {
        extendedStyle |= WS_EX_NOREDIRECTIONBITMAP;
        createCompositionWindow = false;
    }
    return __real___imp_CreateWindowExW(
        extendedStyle,
        className,
        windowName,
        style,
        x,
        y,
        width,
        height,
        parent,
        menu,
        instance,
        parameter);
}

extern "C" CreateWindowExWFunction __wrap___imp_CreateWindowExW =
    vibrance_CreateWindowExW;
#endif

static GLFWwindow* build_glfw_window_impl(const GlfwWindowCreateInfo& createInfo,
    [[maybe_unused]] bool useDesktopLayer)
{
    Logger* logger = Logger::fetch_logger();

    glfwSetErrorCallback([](int code, const char* description) {
        Logger::fetch_logger()->error("GLFW error " + std::to_string(code) + ": " +
            (description ? description : "No description"));
    });

    if (glfwInit() != GLFW_TRUE)
    {
        logger->error("Failed to initialise GLFW.");
        return nullptr;
    }

    glfwDefaultWindowHints();
    glfwWindowHint(GLFW_CLIENT_API, GLFW_NO_API);
    glfwWindowHint(GLFW_RESIZABLE, GLFW_TRUE);
    glfwWindowHint(
        GLFW_FOCUSED,
        createInfo.focusOnShow ? GLFW_TRUE : GLFW_FALSE);
#ifdef GLFW_FOCUS_ON_SHOW
    glfwWindowHint(
        GLFW_FOCUS_ON_SHOW,
        createInfo.focusOnShow ? GLFW_TRUE : GLFW_FALSE);
#endif
    const bool deferInitialShow =
        createInfo.desktopPopup ||
        !createInfo.focusOnShow ||
        !createInfo.showInTaskbar ||
        !createInfo.showInAltTab ||
        createInfo.position.has_value();
    if (deferInitialShow)
    {


        glfwWindowHint(GLFW_VISIBLE, GLFW_FALSE);
    }
#ifdef GLFW_SCALE_TO_MONITOR



    glfwWindowHint(GLFW_SCALE_TO_MONITOR, GLFW_FALSE);
#endif
#ifdef GLFW_SCALE_FRAMEBUFFER
    glfwWindowHint(GLFW_SCALE_FRAMEBUFFER, GLFW_TRUE);
#endif

    if (!createInfo.decorated)
    {
        glfwWindowHint(GLFW_DECORATED, GLFW_FALSE);
    }
    if (createInfo.alwaysOnTop && glfw_controls_window_placement())
    {
        glfwWindowHint(GLFW_FLOATING, GLFW_TRUE);
    }

    if (createInfo.transparentFramebuffer)
    {
        glfwWindowHint(GLFW_ALPHA_BITS, 8);
#ifdef GLFW_TRANSPARENT_FRAMEBUFFER
        glfwWindowHint(GLFW_TRANSPARENT_FRAMEBUFFER, GLFW_TRUE);
#endif
    }

#if defined(_WIN32) && defined(__MINGW32__)
    CompositionWindowCreationScope compositionCreation(
        createInfo.windowsCompositionSurface);
#endif
#if defined(__unix__) && !defined(__APPLE__)
    if (createInfo.showInTaskbar || createInfo.showInAltTab)
        vibrance::unix_window::apply_application_hints();
#endif
    GLFWwindow* window = glfwCreateWindow(createInfo.width, createInfo.height, createInfo.name, nullptr, nullptr);
    if (window)
    {
#if defined(_WIN32)



        apply_embedded_application_icon(window);
        if (!createInfo.focusOnShow &&
            !createInfo.showInTaskbar && !createInfo.showInAltTab)
        {



            HWND nativeWindow = glfwGetWin32Window(window);
            const LONG_PTR style = GetWindowLongPtrW(nativeWindow, GWL_EXSTYLE);
            SetWindowLongPtrW(nativeWindow, GWL_EXSTYLE, style | WS_EX_NOACTIVATE);
        }
#endif
#if defined(__unix__) && !defined(__APPLE__)
        vibrance::unix_window::configure(window, createInfo, useDesktopLayer);
#endif
        if (createInfo.position)
        {
            set_glfw_window_position(
                window,
                createInfo.position->x,
                createInfo.position->y);
        }
        set_glfw_window_always_on_top(
            window,
            createInfo.alwaysOnTop);
        set_glfw_window_application_presence(
            window,
            createInfo.showInTaskbar,
            createInfo.showInAltTab);
        if (deferInitialShow)
        {
#if defined(__unix__) && !defined(__APPLE__)
            if (!vibrance::unix_window::show_popup(window))
#endif
                glfwShowWindow(window);

            set_glfw_window_application_presence(
                window,
                createInfo.showInTaskbar,
                createInfo.showInAltTab);
        }
        log_window_features(window, createInfo);

        std::stringstream line;
        line << "GLFW window for \"" << createInfo.name << "\" initialised successfully with dimensions "
            << createInfo.width << "x" << createInfo.height << ".";
        logger->print(line.str());
    }
    else
    {
        logger->print("Failed to create GLFW window");
        terminate_glfw();
    }

    return window;
}

GLFWwindow* build_glfw_window(const GlfwWindowCreateInfo& createInfo)
{
    return build_glfw_window_impl(createInfo, false);
}

GlfwWindowHost::GlfwWindowHost(GlfwWindowHostOptions options) :
    hostOptions(std::move(options))
{
}

GlfwWindowHost::~GlfwWindowHost()
{
    close();
}

GlfwWindowHost::GlfwWindowHost(GlfwWindowHost&& other) noexcept :
    hostOptions(std::move(other.hostOptions)),
    hostedWindow(other.hostedWindow),
    hostedEngine(std::move(other.hostedEngine))
{
    other.hostedWindow = nullptr;
}

GlfwWindowHost& GlfwWindowHost::operator=(GlfwWindowHost&& other) noexcept
{
    if (this == &other)
    {
        return *this;
    }

    close();
    hostOptions = std::move(other.hostOptions);
    hostedWindow = other.hostedWindow;
    hostedEngine = std::move(other.hostedEngine);
    other.hostedWindow = nullptr;
    return *this;
}

void GlfwWindowHost::set_options(GlfwWindowHostOptions options)
{
    const bool reopen = is_open();
    close();
    hostOptions = std::move(options);
    if (reopen)
    {
        open();
    }
}

const GlfwWindowHostOptions& GlfwWindowHost::options() const
{
    return hostOptions;
}

std::unique_ptr<Engine> vibrance::glfw::create_window_engine(const EngineCreateInfo& requestedInfo)
{
#if defined(_WIN32)
    auto info = requestedInfo;
    const auto configureVulkan = [](EngineCreateInfo& candidate) {
        candidate.renderBackend = RenderBackend::eVulkan;
        candidate.instanceExtensions = glfw_required_instance_extensions(candidate.instanceExtensionCount);
    };
    const bool recovered = vibrance::win32::using_vulkan_after_directx_failure();
    const bool restartRecovery = vibrance::win32::directx_startup_recovery_requested();
    if ((recovered || restartRecovery) && info.renderBackend == RenderBackend::eDirectX12) configureVulkan(info);
    auto* logger = Logger::fetch_logger();
    const auto backendName = std::string(render_backend_name(info.renderBackend));
    logger->info("Starting " + backendName + " renderer for " + info.applicationName + ".");
    if (info.renderBackend == RenderBackend::eVulkan && restartRecovery)
    {
        auto engine = std::make_unique<Engine>(info);
        if (engine->ready())
            vibrance::win32::record_directx_recovery(static_cast<HWND>(info.nativeWindowHandle), info.applicationName, {});
        return engine;
    }
    if (!recovered &&
        (info.renderBackend == RenderBackend::eDirectX12 || info.renderBackend == configured_render_backend()))
    {
        std::string failure;
        try
        {
            std::optional<vibrance::win32::DirectXStartupSignal> startup;
            if (info.renderBackend == RenderBackend::eDirectX12) startup.emplace();
            auto engine = std::make_unique<Engine>(info);
            if (engine->ready()) return engine;
            failure = engine->renderer_failure_reason();
        }
        catch (const std::exception& error)
        {
            failure = error.what();
            logger->error(backendName + " renderer initialisation failed: " + failure);
        }

        auto fallback = info;
        if (info.renderBackend == RenderBackend::eDirectX12)
        {
            configureVulkan(fallback);
        }
        else
        {
            fallback.renderBackend = RenderBackend::eDirectX12;
            fallback.instanceExtensions = nullptr;
            fallback.instanceExtensionCount = 0u;
        }
        logger->warning("Retrying " + std::string(info.applicationName) + " with " +
            std::string(render_backend_name(fallback.renderBackend)) + ".");
        std::optional<vibrance::win32::DirectXStartupSignal> startup;
        if (fallback.renderBackend == RenderBackend::eDirectX12) startup.emplace();
        auto engine = std::make_unique<Engine>(fallback);
        if (engine->ready() && fallback.renderBackend == RenderBackend::eVulkan)
            vibrance::win32::record_directx_recovery(static_cast<HWND>(info.nativeWindowHandle), info.applicationName, failure);
        return engine;
    }
    return std::make_unique<Engine>(info);
#else
    return std::make_unique<Engine>(requestedInfo);
#endif
}

bool GlfwWindowHost::open()
{
    close();

    const PresentationBackend requestedPresentationBackend =
        hostOptions.presentationBackend.value_or(
#if defined(_WIN32)
            hostOptions.transparentFramebuffer ?
                PresentationBackend::eWindowsCompositionD3D11 :
                PresentationBackend::eNative
#else
            PresentationBackend::eNative
#endif
        );

    GlfwWindowCreateInfo windowInfo = {};
    windowInfo.width = std::max(hostOptions.size.x, 1);
    windowInfo.height = std::max(hostOptions.size.y, 1);
    windowInfo.name = hostOptions.title.c_str();
    windowInfo.transparentFramebuffer = hostOptions.transparentFramebuffer;
    windowInfo.windowsCompositionSurface =
        hostOptions.transparentFramebuffer &&
        requestedPresentationBackend ==
            PresentationBackend::eWindowsCompositionD3D11;
    windowInfo.decorated = hostOptions.decorated;
    windowInfo.alwaysOnTop = hostOptions.alwaysOnTop;
    windowInfo.focusOnShow = hostOptions.focusOnShow;
    windowInfo.showInTaskbar = hostOptions.showInTaskbar;
    windowInfo.showInAltTab = hostOptions.showInAltTab;
    if (hostOptions.placement)
    {
        windowInfo.width = std::max(hostOptions.placement->size.x, 1);
        windowInfo.height = std::max(hostOptions.placement->size.y, 1);
        windowInfo.decorated = hostOptions.placement->decorated;
        windowInfo.alwaysOnTop = hostOptions.placement->alwaysOnTop;
        windowInfo.position = hostOptions.placement->position;
    }
    else if (hostOptions.position)
    {
        windowInfo.position = hostOptions.position;
    }
    else if (hostOptions.positioning)
    {
        windowInfo.position = resolve_glfw_window_position(
            { windowInfo.width, windowInfo.height },
            *hostOptions.positioning);
    }

    hostedWindow = build_glfw_window_impl(windowInfo, hostOptions.placement.has_value());
    if (!hostedWindow)
    {
        return false;
    }

    if (hostOptions.placement)
    {
        if (!apply_glfw_window_placement(hostedWindow, *hostOptions.placement))
        {
            close();
            return false;
        }
    }
    int framebufferWidth = 0;
    int framebufferHeight = 0;
    if (!glfw_framebuffer_size(
            hostedWindow,
            framebufferWidth,
            framebufferHeight))
    {
        close();
        return false;
    }

    EngineCreateInfo engineInfo = {};
    engineInfo.applicationName = hostOptions.title.c_str();
    engineInfo.framebufferWidth = static_cast<uint32_t>(
        std::max(framebufferWidth, 0));
    engineInfo.framebufferHeight = static_cast<uint32_t>(
        std::max(framebufferHeight, 0));
    engineInfo.maxRenderPixels = hostOptions.maxRenderPixels;
    engineInfo.msaaSamples = hostOptions.msaaSamples;
    engineInfo.presentMode = hostOptions.presentMode;
    engineInfo.renderBackend = hostOptions.renderBackend;
    engineInfo.presentationBackend = requestedPresentationBackend;
    engineInfo.targetFrameRate = hostOptions.targetFrameRate;
    engineInfo.surfaceUserData = hostedWindow;
    engineInfo.nativeWindowHandle =
        glfw_native_window_handle(hostedWindow);
    engineInfo.createSurface = vibrance_glfw_create_surface;
    engineInfo.transparentFramebuffer =
        hostOptions.transparentFramebuffer;
    engineInfo.enableAudio = hostOptions.enableAudio;
    const bool configureVulkan = engineInfo.renderBackend == RenderBackend::eVulkan;
    if (configureVulkan)
        engineInfo.instanceExtensions = glfw_required_instance_extensions(engineInfo.instanceExtensionCount);
    if (hostOptions.configureEngine)
    {
        hostOptions.configureEngine(engineInfo);
    }
    if (!configureVulkan && engineInfo.renderBackend == RenderBackend::eVulkan && !engineInfo.instanceExtensions)
        engineInfo.instanceExtensions = glfw_required_instance_extensions(engineInfo.instanceExtensionCount);

    try
    {
        hostedEngine = vibrance::glfw::create_window_engine(engineInfo);
    }
    catch (const std::exception& error)
    {
        if (Logger* logger = Logger::fetch_logger())
        {
            logger->error(
                std::string("Window host could not create its renderer: ") +
                error.what());
        }
        close();
        return false;
    }
    if (!hostedEngine->ready())
    {
        if (Logger* logger = Logger::fetch_logger())
        {
            logger->error(
                "Window host renderer initialisation did not complete.");
        }
        close();
        return false;
    }
    return true;
}

void GlfwWindowHost::close()
{
    hostedEngine.reset();
    if (hostedWindow)
    {
        destroy_glfw_window(hostedWindow);
        hostedWindow = nullptr;
    }
}

bool GlfwWindowHost::is_open() const
{
    return hostedWindow != nullptr && hostedEngine != nullptr;
}

GLFWwindow* GlfwWindowHost::window() const
{
    return hostedWindow;
}

Engine* GlfwWindowHost::engine() const
{
    return hostedEngine.get();
}

void destroy_glfw_window(GLFWwindow* window)
{
    if (window)
    {
#if defined(__APPLE__)
        glfw_macos_forget_window(window);
#endif
#if defined(__unix__) && !defined(__APPLE__)
        vibrance::unix_window::forget(window);
#endif
        pointerPositionQueries.erase(window);
        glfwDestroyWindow(window);
    }
}

void terminate_glfw()
{
#if defined(_WIN32)
    monitorHardwareNames.clear();
    monitorNamesDirty = true;
    monitorNamesCallbackInstalled = false;
    previousMonitorCallback = nullptr;
#endif
#if defined(__APPLE__)
    glfw_macos_forget_window(nullptr);
#endif
#if defined(__unix__) && !defined(__APPLE__)
    vibrance::unix_window::shutdown();
#endif
    glfwTerminate();
}

std::vector<GlfwMonitorInfo> glfw_connected_monitors()
{
    std::vector<GlfwMonitorInfo> result;
    if (glfwInit() != GLFW_TRUE)
    {
        return result;
    }
    int count = 0;
    GLFWmonitor** monitors = glfwGetMonitors(&count);
    GLFWmonitor* primary = glfwGetPrimaryMonitor();
#if defined(_WIN32)
    if (monitors && count > 0) refresh_monitor_hardware_names(monitors, count);
#endif
    std::unordered_map<std::string, std::uint32_t> idOccurrences;
    result.reserve(static_cast<std::size_t>(std::max(count, 0)));
    for (int index = 0; monitors && index < count; ++index)
    {
        GLFWmonitor* monitor = monitors[index];
        const GLFWvidmode* videoMode = glfwGetVideoMode(monitor);
        if (!monitor || !videoMode || videoMode->width <= 0 ||
            videoMode->height <= 0)
        {
            continue;
        }
        GlfwMonitorInfo info = {};
        info.handle = monitor;
        info.primary = monitor == primary;
        if (const char* name = glfwGetMonitorName(monitor))
        {
            info.name = name;
        }
#if defined(_WIN32)
        if (const auto name = monitorHardwareNames.find(monitor);
            name != monitorHardwareNames.end() && !name->second.empty())
            info.name = name->second;
#endif
        glfwGetMonitorPos(
            monitor,
            &info.position.x,
            &info.position.y);
        info.size = { videoMode->width, videoMode->height };
        glfwGetMonitorContentScale(monitor,
            &info.contentScale.x, &info.contentScale.y);
        glfwGetMonitorWorkarea(
            monitor,
            &info.workPosition.x,
            &info.workPosition.y,
            &info.workSize.x,
            &info.workSize.y);
        if (info.workSize.x <= 0 || info.workSize.y <= 0)
        {
            info.workPosition = info.position;
            info.workSize = info.size;
        }
        std::string baseId = glfw_monitor_identifier(monitor);
        if (baseId.empty())
        {
            int physicalWidth = 0;
            int physicalHeight = 0;
            glfwGetMonitorPhysicalSize(
                monitor,
                &physicalWidth,
                &physicalHeight);
            baseId = "display:" + info.name + ":" +
                std::to_string(physicalWidth) + "x" +
                std::to_string(physicalHeight);
        }
        const std::uint32_t occurrence = idOccurrences[baseId]++;
        info.id = occurrence == 0u ?
            std::move(baseId) :
            baseId + "#" + std::to_string(occurrence + 1u);
        result.push_back(std::move(info));
    }
    return result;
}

glm::ivec2 glfw_aligned_window_position(
    glm::ivec2 areaPosition,
    glm::ivec2 areaSize,
    glm::ivec2 windowSize,
    GlfwWindowAlignment alignment,
    glm::ivec4 margins,
    glm::ivec2 offset)
{
    areaSize = glm::max(areaSize, glm::ivec2(1));
    windowSize = glm::max(windowSize, glm::ivec2(1));
    margins = glm::max(margins, glm::ivec4(0));

    const glm::ivec2 start = areaPosition + glm::ivec2(
        std::min(margins.x, areaSize.x - 1),
        std::min(margins.y, areaSize.y - 1));
    const glm::ivec2 end = areaPosition + areaSize - glm::ivec2(
        std::min(margins.z, areaSize.x - 1),
        std::min(margins.w, areaSize.y - 1));
    const glm::ivec2 available = glm::max(end - start, glm::ivec2(1));

    int horizontal = 1;
    int vertical = 1;
    switch (alignment)
    {
        case GlfwWindowAlignment::eTopLeft:
            horizontal = 0;
            vertical = 0;
            break;
        case GlfwWindowAlignment::eTopCenter:
            vertical = 0;
            break;
        case GlfwWindowAlignment::eTopRight:
            horizontal = 2;
            vertical = 0;
            break;
        case GlfwWindowAlignment::eMiddleLeft:
            horizontal = 0;
            break;
        case GlfwWindowAlignment::eMiddleRight:
            horizontal = 2;
            break;
        case GlfwWindowAlignment::eBottomLeft:
            horizontal = 0;
            vertical = 2;
            break;
        case GlfwWindowAlignment::eBottomCenter:
            vertical = 2;
            break;
        case GlfwWindowAlignment::eBottomRight:
            horizontal = 2;
            vertical = 2;
            break;
        case GlfwWindowAlignment::eCenter:
        default:
            break;
    }

    const glm::ivec2 remaining = glm::max(
        available - windowSize,
        glm::ivec2(0));
    glm::ivec2 result = start + glm::ivec2(
        horizontal == 0 ? 0 : horizontal == 2 ? remaining.x : remaining.x / 2,
        vertical == 0 ? 0 : vertical == 2 ? remaining.y : remaining.y / 2) +
        offset;
    const glm::ivec2 maximum = glm::max(
        start,
        end - windowSize);
    return glm::clamp(result, start, maximum);
}

glm::ivec2 glfw_fitted_window_size(
    glm::ivec2 areaSize,
    glm::ivec2 requestedSize,
    glm::ivec4 margins)
{
    areaSize = glm::max(areaSize, glm::ivec2(1));
    requestedSize = glm::max(requestedSize, glm::ivec2(1));
    margins = glm::max(margins, glm::ivec4(0));
    const glm::ivec2 available = glm::max(
        areaSize - glm::ivec2(
            std::min(margins.x, areaSize.x - 1) +
                std::min(margins.z, areaSize.x - 1),
            std::min(margins.y, areaSize.y - 1) +
                std::min(margins.w, areaSize.y - 1)),
        glm::ivec2(1));
    return glm::min(requestedSize, available);
}

const GlfwMonitorInfo* vibrance::detail::window_position_monitor(std::span<const GlfwMonitorInfo> monitors,
    const GlfwWindowPositionOptions& options)
{
    if (monitors.empty()) return nullptr;
    if (!options.monitorId.empty())
    {
        const auto match = std::ranges::find(monitors, options.monitorId, &GlfwMonitorInfo::id);
        if (match != monitors.end()) return &*match;
    }
    if (options.referencePoint)
    {
        const auto distance = [&](const GlfwMonitorInfo& monitor) {
            const auto maximum = monitor.position + glm::max(monitor.size, glm::ivec2(1)) - glm::ivec2(1);
            const auto nearest = glm::clamp(*options.referencePoint, monitor.position, maximum);
            const auto delta = glm::dvec2(*options.referencePoint) - glm::dvec2(nearest);
            return glm::dot(delta, delta);
        };
        return &*std::ranges::min_element(monitors, {}, distance);
    }
    const auto primary = std::ranges::find(monitors, true, &GlfwMonitorInfo::primary);
    return primary == monitors.end() ? &monitors.front() : &*primary;
}

std::optional<glm::ivec2> resolve_glfw_window_size(
    glm::ivec2 requestedSize,
    const GlfwWindowPositionOptions& options)
{
    const auto monitors = glfw_connected_monitors();
    const auto* selected = vibrance::detail::window_position_monitor(monitors, options);
    if (!selected) return std::nullopt;
    return glfw_fitted_window_size(selected->workSize, requestedSize, options.margins);
}

std::optional<glm::ivec2> resolve_glfw_window_position(
    glm::ivec2 windowSize,
    const GlfwWindowPositionOptions& options)
{
    const auto monitors = glfw_connected_monitors();
    const auto* selected = vibrance::detail::window_position_monitor(monitors, options);
    if (!selected) return std::nullopt;
    return glfw_aligned_window_position(selected->workPosition, selected->workSize, windowSize,
        options.alignment, options.margins, options.offset);
}

#if !defined(__APPLE__)
std::string glfw_monitor_identifier(GLFWmonitor* monitor)
{
    if (!monitor)
    {
        return {};
    }
#if defined(_WIN32)
    if (const char* device = glfwGetWin32Monitor(monitor);
        device && device[0] != '\0')
    {
        return "windows:" + std::string(device);
    }
#endif
    return {};
}
#endif

bool glfw_screen_cursor_position(
    GLFWwindow* referenceWindow,
    glm::ivec2& position)
{
#if defined(_WIN32)
    POINT point {};
    if (GetCursorPos(&point))
    {
        position = { point.x, point.y };
        return true;
    }
#endif
    int windowX = 0;
    int windowY = 0;
    if (!glfw_window_position(referenceWindow, windowX, windowY))
    {
        return false;
    }
    double cursorX = 0.0;
    double cursorY = 0.0;
    glfwGetCursorPos(referenceWindow, &cursorX, &cursorY);
    position = {
        windowX + static_cast<int>(cursorX),
        windowY + static_cast<int>(cursorY)
    };
    return true;
}

int vibrance_glfw_create_surface(void* instance, void* userData, void* surfaceOut)
{
#if defined(__APPLE__)
    (void)instance; (void)userData; (void)surfaceOut;
    return -1;
#else
    return glfwCreateWindowSurface(
        static_cast<VkInstance>(instance),
        static_cast<GLFWwindow*>(userData),
        nullptr,
        static_cast<VkSurfaceKHR*>(surfaceOut));
#endif
}

const char** glfw_required_instance_extensions(uint32_t& count)
{
    count = 0u;
#if defined(__APPLE__)
    return nullptr;
#else
    return glfwGetRequiredInstanceExtensions(&count);
#endif
}

bool glfw_framebuffer_size(GLFWwindow* window, int& width, int& height)
{
    width = 0;
    height = 0;
    if (!window)
    {
        return false;
    }
    glfwGetFramebufferSize(window, &width, &height);
    return width > 0 && height > 0;
}

bool glfw_window_size(GLFWwindow* window, int& width, int& height)
{
    width = 0;
    height = 0;
    if (!window)
    {
        return false;
    }
    glfwGetWindowSize(window, &width, &height);
    return width > 0 && height > 0;
}

bool glfw_window_position(GLFWwindow* window, int& x, int& y)
{
    x = 0;
    y = 0;
    if (!window)
    {
        return false;
    }
#if defined(__unix__) && !defined(__APPLE__)
    if (!glfw_controls_window_placement())
    {
        return vibrance::unix_window::fixed_position(window, x, y);
    }
#endif
    glfwGetWindowPos(window, &x, &y);
    return true;
}

bool glfw_cursor_window_point(GLFWwindow* window, glm::vec2& point)
{
    point = glm::vec2(0.0f);
    if (!window)
    {
        return false;
    }

    double cursorX = 0.0;
    double cursorY = 0.0;
    glfwGetCursorPos(window, &cursorX, &cursorY);
    point = { static_cast<float>(cursorX), static_cast<float>(cursorY) };
    return true;
}

bool glfw_window_focused(GLFWwindow* window)
{
    return window && glfwGetWindowAttrib(window, GLFW_FOCUSED) == GLFW_TRUE;
}

bool glfw_window_hovered(GLFWwindow* window)
{
#if defined(__APPLE__)



    if (!window)
        return false;
    double x = 0.0, y = 0.0;
    int width = 0, height = 0;
    glfwGetCursorPos(window, &x, &y);
    glfwGetWindowSize(window, &width, &height);
    if (x < 0.0 || y < 0.0 || x >= width || y >= height)
        return false;
#endif
#ifdef GLFW_HOVERED
    return window && glfwGetWindowAttrib(window, GLFW_HOVERED) == GLFW_TRUE;
#else
    if (!window)
    {
        return false;
    }

    int width = 0;
    int height = 0;
    if (!glfw_window_size(window, width, height))
    {
        return false;
    }

    glm::vec2 point(0.0f);
    if (!glfw_cursor_window_point(window, point))
    {
        return false;
    }
    return point.x >= 0.0f && point.y >= 0.0f &&
        point.x < static_cast<float>(width) &&
        point.y < static_cast<float>(height);
#endif
}

glm::vec2 glfw_content_scale(GLFWwindow* window)
{
    float xscale = 1.0f;
    float yscale = 1.0f;
    if (window)
    {
        glfwGetWindowContentScale(window, &xscale, &yscale);
    }
    return {
        std::max(xscale, 0.25f),
        std::max(yscale, 0.25f)
    };
}

double glfw_time_seconds()
{
    return glfwGetTime();
}

bool glfw_window_should_close(GLFWwindow* window)
{
    return !window || glfwWindowShouldClose(window);
}

void poll_glfw_events()
{
    glfwPollEvents();
#if defined(_WIN32)
    vibrance::win32::show_renderer_recovery_dialogue();
#endif
}

uint32_t glfw_monitor_refresh_rate(GLFWmonitor* monitor)
{
    const GLFWvidmode* mode = monitor ? glfwGetVideoMode(monitor) : nullptr;
    return mode ? static_cast<uint32_t>(std::clamp(mode->refreshRate, 1, 1000)) : 60u;
}

void wait_glfw_events(double timeoutSeconds)
{
    if (timeoutSeconds > 0.0 && std::isfinite(timeoutSeconds))
    {
#if defined(_WIN32)



        static thread_local vibrance::win32::GlfwEventWaitTimer timer;
        vibrance::win32::wait_for_glfw_events(timer, timeoutSeconds);
        poll_glfw_events();
#else
        glfwWaitEventsTimeout(timeoutSeconds);
#endif
    }
    else
    {
        poll_glfw_events();
    }
}

void focus_glfw_window(GLFWwindow* window)
{
    if (!window)
    {
        return;
    }
#if defined(__unix__) && !defined(__APPLE__)
    if (vibrance::unix_window::focus_popup(window)) return;
#endif
    glfwShowWindow(window);
#if defined(__APPLE__)
    glfw_macos_refresh_application_presence();
#endif
    glfwFocusWindow(window);
}

void set_glfw_window_visible(GLFWwindow* window, bool visible)
{
    if (!window)
    {
        return;
    }
    if (visible)
    {
        glfwShowWindow(window);
    }
    else
    {
        glfwHideWindow(window);
    }
#if defined(__APPLE__)
    glfw_macos_refresh_application_presence();
#endif
}

void set_glfw_window_title(GLFWwindow* window, const char* title)
{
    if (window && title)
    {
        glfwSetWindowTitle(window, title);
    }
}

void set_glfw_window_decorated(GLFWwindow* window, bool decorated)
{
    if (!window)
    {
        return;
    }
    glfwSetWindowAttrib(
        window,
        GLFW_DECORATED,
        decorated ? GLFW_TRUE : GLFW_FALSE);
#if defined(_WIN32)
    HWND nativeWindow = glfwGetWin32Window(window);
    if (nativeWindow)
    {
        LONG_PTR style = GetWindowLongPtrW(nativeWindow, GWL_STYLE);
        if (decorated)
        {
            style |= WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX |
                WS_MAXIMIZEBOX | WS_SYSMENU;
        }
        else
        {
            style &= ~(WS_CAPTION | WS_THICKFRAME | WS_MINIMIZEBOX |
                WS_MAXIMIZEBOX | WS_SYSMENU);
        }
        SetWindowLongPtrW(nativeWindow, GWL_STYLE, style);
        SetWindowPos(
            nativeWindow,
            nullptr,
            0,
            0,
            0,
            0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
                SWP_NOACTIVATE | SWP_FRAMECHANGED);
    }
#endif
}

void set_glfw_window_always_on_top(GLFWwindow* window, bool alwaysOnTop)
{
    if (!window) return;
#if defined(__unix__) && !defined(__APPLE__)
    if (!glfw_controls_window_placement())
    {
        vibrance::unix_window::set_above(window, alwaysOnTop);
        return;
    }
#endif
    const int desiredFloating = alwaysOnTop ? GLFW_TRUE : GLFW_FALSE;
    if (glfwGetWindowAttrib(window, GLFW_FLOATING) != desiredFloating)
    {
        glfwSetWindowAttrib(window, GLFW_FLOATING, desiredFloating);
    }
#if defined(_WIN32)
    HWND nativeWindow = glfwGetWin32Window(window);
    if (nativeWindow)
    {
        SetWindowPos(
            nativeWindow,
            alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
            0,
            0,
            0,
            0,
            SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE);
    }
#endif
}

#if !defined(__APPLE__)
void set_glfw_window_application_presence(
    GLFWwindow* window,
    bool showInTaskbar,
    bool showInAltTab)
{
    if (!window)
    {
        return;
    }
#if defined(_WIN32)
    HWND nativeWindow = glfwGetWin32Window(window);
    if (!nativeWindow)
    {
        return;
    }

    LONG_PTR extendedStyle = GetWindowLongPtrW(
        nativeWindow,
        GWL_EXSTYLE);
    if (showInAltTab)
    {
        extendedStyle &= ~static_cast<LONG_PTR>(WS_EX_TOOLWINDOW);
    }
    else
    {
        extendedStyle |= WS_EX_TOOLWINDOW;
    }
    if (showInTaskbar)
    {
        extendedStyle |= WS_EX_APPWINDOW;
    }
    else
    {
        extendedStyle &= ~static_cast<LONG_PTR>(WS_EX_APPWINDOW);
    }
    SetWindowLongPtrW(nativeWindow, GWL_EXSTYLE, extendedStyle);
    SetWindowPos(
        nativeWindow,
        nullptr,
        0,
        0,
        0,
        0,
        SWP_NOMOVE | SWP_NOSIZE | SWP_NOZORDER |
            SWP_NOACTIVATE | SWP_FRAMECHANGED);



    const HRESULT comInitialised = CoInitializeEx(
        nullptr,
        COINIT_APARTMENTTHREADED);
    ITaskbarList* taskbar = nullptr;
    const HRESULT created = CoCreateInstance(
        CLSID_TaskbarList,
        nullptr,
        CLSCTX_INPROC_SERVER,
        IID_ITaskbarList,
        reinterpret_cast<void**>(&taskbar));
    if (SUCCEEDED(created) && taskbar)
    {
        if (SUCCEEDED(taskbar->HrInit()))
        {
            if (showInTaskbar)
            {
                taskbar->AddTab(nativeWindow);
            }
            else
            {
                taskbar->DeleteTab(nativeWindow);
            }
        }
        taskbar->Release();
    }
    if (SUCCEEDED(comInitialised))
    {
        CoUninitialize();
    }
#elif defined(__unix__)
    vibrance::unix_window::set_presence(window, showInTaskbar, showInAltTab);
#else
    (void)showInTaskbar;
    (void)showInAltTab;
#endif
}
#endif

#if !defined(__APPLE__)
bool apply_glfw_window_placement(
    GLFWwindow* window,
    const GlfwWindowPlacement& placement)
{
    if (!window || placement.size.x <= 0 || placement.size.y <= 0)
    {
        return false;
    }
    set_glfw_window_decorated(window, placement.decorated);
#if defined(_WIN32)



    const int desiredFloating = placement.alwaysOnTop ? GLFW_TRUE : GLFW_FALSE;
    if (glfwGetWindowAttrib(window, GLFW_FLOATING) != desiredFloating)
    {
        glfwSetWindowAttrib(window, GLFW_FLOATING, desiredFloating);
    }
    HWND nativeWindow = glfwGetWin32Window(window);
    if (!nativeWindow)
    {
        return false;
    }


    const bool currentlyTopmost =
        (GetWindowLongPtrW(nativeWindow, GWL_EXSTYLE) & WS_EX_TOPMOST) != 0;
    const UINT zOrderFlags = currentlyTopmost == placement.alwaysOnTop ?
        SWP_NOZORDER : 0u;
    return SetWindowPos(
        nativeWindow,
        placement.alwaysOnTop ? HWND_TOPMOST : HWND_NOTOPMOST,
        placement.position.x,
        placement.position.y,
        placement.size.x,
        placement.size.y,

        SWP_NOACTIVATE | SWP_FRAMECHANGED | zOrderFlags) != FALSE;
#else


    set_glfw_window_position(window, placement.position.x, placement.position.y);
    glfwSetWindowSize(window, placement.size.x, placement.size.y);
    set_glfw_window_always_on_top(window, placement.alwaysOnTop);
    return true;
#endif
}
#endif

void set_glfw_window_position(GLFWwindow* window, int x, int y)
{
    if (!window) return;
#if defined(__unix__) && !defined(__APPLE__)
    if (!glfw_controls_window_placement())
    {
        vibrance::unix_window::set_position(window, { x, y });
        return;
    }
#endif
    glfwSetWindowPos(window, x, y);
}

void set_glfw_window_size(GLFWwindow* window, int width, int height)
{
    if (window)
    {
#if defined(_WIN32)
        if (!glfwGetWindowMonitor(window))
        {
            int x = 0, y = 0;
            glfwGetWindowPos(window, &x, &y);
            set_glfw_window_bounds(window, x, y, width, height);
            return;
        }
#endif
        glfwSetWindowSize(window, std::max(width, 1), std::max(height, 1));
    }
}

void set_glfw_window_bounds(GLFWwindow* window, int x, int y, int width, int height)
{
    if (!window) return;
    width = std::max(width, 1);
    height = std::max(height, 1);
    int currentX = 0, currentY = 0, currentWidth = 0, currentHeight = 0;
    const bool positioned = glfw_window_position(window, currentX, currentY);
    glfwGetWindowSize(window, &currentWidth, &currentHeight);
    const bool moved = positioned && (currentX != x || currentY != y);
    const bool resized = currentWidth != width || currentHeight != height;
    if (!moved && !resized) return;
#if defined(_WIN32)
    if (!glfwGetWindowMonitor(window))
    {
        const HWND nativeWindow = glfwGetWin32Window(window);
        const auto style = static_cast<DWORD>(GetWindowLongPtrW(nativeWindow, GWL_STYLE));
        const auto extendedStyle = static_cast<DWORD>(GetWindowLongPtrW(nativeWindow, GWL_EXSTYLE));
        RECT bounds { 0, 0, width, height };
        const auto user32 = GetModuleHandleW(L"user32.dll");
        const auto getDpi = reinterpret_cast<UINT(WINAPI*)(HWND)>(
            GetProcAddress(user32, "GetDpiForWindow"));
        const auto adjustForDpi = reinterpret_cast<BOOL(WINAPI*)(LPRECT, DWORD, BOOL, DWORD, UINT)>(
            GetProcAddress(user32, "AdjustWindowRectExForDpi"));
        if (getDpi && adjustForDpi)
            adjustForDpi(&bounds, style, GetMenu(nativeWindow) != nullptr, extendedStyle, getDpi(nativeWindow));
        else
            AdjustWindowRectEx(&bounds, style, GetMenu(nativeWindow) != nullptr, extendedStyle);
        UINT flags = SWP_NOACTIVATE | SWP_NOOWNERZORDER | SWP_NOZORDER;
        if (!moved) flags |= SWP_NOMOVE;
        if (!resized) flags |= SWP_NOSIZE;
        else flags |= SWP_NOCOPYBITS;
        SetWindowPos(nativeWindow, nullptr, x + bounds.left, y + bounds.top,
            bounds.right - bounds.left, bounds.bottom - bounds.top, flags);
        return;
    }
#endif
    if (moved) set_glfw_window_position(window, x, y);
    if (resized) glfwSetWindowSize(window, width, height);
}

void set_glfw_window_should_close(GLFWwindow* window, bool shouldClose)
{
    if (window)
    {
        glfwSetWindowShouldClose(window, shouldClose ? GLFW_TRUE : GLFW_FALSE);
    }
}


#if !defined(__APPLE__)
void* glfw_native_window_handle(GLFWwindow* window)
{
#if defined(_WIN32)
    return window ? static_cast<void*>(glfwGetWin32Window(window)) : nullptr;
#else
    (void)window;
    return nullptr;
#endif
}

#endif
#if !defined(__APPLE__)
bool begin_glfw_native_window_drag(GLFWwindow* window)
{
#if defined(__unix__) && !defined(__APPLE__)
    return vibrance::unix_window::begin_move(window);
#else
    (void)window;
    return false;
#endif
}
#endif

void iconify_glfw_window(GLFWwindow* window)
{
    if (window)
    {
        glfwIconifyWindow(window);
    }
}

void maximize_glfw_window(GLFWwindow* window)
{
    if (window)
    {
        glfwMaximizeWindow(window);
    }
}

void restore_glfw_window(GLFWwindow* window)
{
    if (window)
    {
        glfwRestoreWindow(window);
    }
}

bool glfw_window_maximized(GLFWwindow* window)
{
    return window && glfwGetWindowAttrib(window, GLFW_MAXIMIZED) == GLFW_TRUE;
}

bool glfw_window_monitor_work_area(
    GLFWwindow* window,
    glm::ivec2& position,
    glm::ivec2& size)
{
    position = { 0, 0 };
    size = { 0, 0 };
    GLFWmonitor* monitor = monitor_for_window(window);
    if (!monitor)
    {
        return false;
    }
    glfwGetMonitorWorkarea(
        monitor,
        &position.x,
        &position.y,
        &size.x,
        &size.y);
    return size.x > 0 && size.y > 0;
}

bool set_glfw_window_fullscreen(
    GLFWwindow* window,
    bool fullscreen,
    glm::ivec2 windowedPosition,
    glm::ivec2 windowedSize)
{
    if (!window)
    {
        return false;
    }

    if (!fullscreen)
    {
        glfwSetWindowMonitor(
            window,
            nullptr,
            windowedPosition.x,
            windowedPosition.y,
            std::max(windowedSize.x, 1),
            std::max(windowedSize.y, 1),
            GLFW_DONT_CARE);
        return true;
    }

    GLFWmonitor* monitor = monitor_for_window(window);
    const GLFWvidmode* videoMode = monitor ? glfwGetVideoMode(monitor) : nullptr;
    if (!monitor || !videoMode)
    {
        return false;
    }
    glfwSetWindowMonitor(
        window,
        monitor,
        0,
        0,
        videoMode->width,
        videoMode->height,
        videoMode->refreshRate);
    return true;
}

void set_glfw_window_user_pointer(GLFWwindow* window, void* userPointer)
{
    if (window)
    {
        glfwSetWindowUserPointer(window, userPointer);
    }
}

void* glfw_window_user_pointer(GLFWwindow* window)
{
    return window ? glfwGetWindowUserPointer(window) : nullptr;
}

void set_glfw_mouse_passthrough(GLFWwindow* window, bool enabled)
{
#ifdef GLFW_MOUSE_PASSTHROUGH
    if (window)
    {
        glfwSetWindowAttrib(window, GLFW_MOUSE_PASSTHROUGH, enabled ? GLFW_TRUE : GLFW_FALSE);
    }
#else
    (void)window;
    (void)enabled;
#endif
}

void set_glfw_callbacks(GLFWwindow* window, const GlfwCallbackSet& callbacks)
{
    if (!window)
    {
        return;
    }

    glfwSetFramebufferSizeCallback(window, callbacks.framebufferSize);
    glfwSetWindowContentScaleCallback(window, callbacks.contentScale);
    glfwSetMouseButtonCallback(window, callbacks.mouseButton);
    glfwSetScrollCallback(window, callbacks.scroll);
    glfwSetKeyCallback(window, callbacks.key);
    glfwSetCharCallback(window, callbacks.character);
    glfwSetDropCallback(window, callbacks.drop);
}

GlfwCursorSet create_glfw_standard_cursors()
{
    GlfwCursorSet cursors = {};
#ifdef GLFW_IBEAM_CURSOR
    cursors.text = glfwCreateStandardCursor(GLFW_IBEAM_CURSOR);
#endif
#ifdef GLFW_POINTING_HAND_CURSOR
    cursors.pointer = glfwCreateStandardCursor(GLFW_POINTING_HAND_CURSOR);
#elif defined(GLFW_HAND_CURSOR)
    cursors.pointer = glfwCreateStandardCursor(GLFW_HAND_CURSOR);
#endif
#ifdef GLFW_NOT_ALLOWED_CURSOR
    cursors.unavailable = glfwCreateStandardCursor(GLFW_NOT_ALLOWED_CURSOR);
#else
    cursors.unavailable = glfwCreateStandardCursor(GLFW_CURSOR_NORMAL);
#endif
#ifdef GLFW_RESIZE_NWSE_CURSOR
    cursors.resizeNwse = glfwCreateStandardCursor(GLFW_RESIZE_NWSE_CURSOR);
#elif defined(GLFW_HRESIZE_CURSOR)
    cursors.resizeNwse = glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR);
#endif
#ifdef GLFW_RESIZE_NESW_CURSOR
    cursors.resizeNesw = glfwCreateStandardCursor(GLFW_RESIZE_NESW_CURSOR);
#elif defined(GLFW_HRESIZE_CURSOR)
    cursors.resizeNesw = glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR);
#endif
#ifdef GLFW_RESIZE_EW_CURSOR
    cursors.resizeEw = glfwCreateStandardCursor(GLFW_RESIZE_EW_CURSOR);
#elif defined(GLFW_HRESIZE_CURSOR)
    cursors.resizeEw = glfwCreateStandardCursor(GLFW_HRESIZE_CURSOR);
#endif
#ifdef GLFW_RESIZE_NS_CURSOR
    cursors.resizeNs = glfwCreateStandardCursor(GLFW_RESIZE_NS_CURSOR);
#elif defined(GLFW_VRESIZE_CURSOR)
    cursors.resizeNs = glfwCreateStandardCursor(GLFW_VRESIZE_CURSOR);
#endif
    return cursors;
}

void destroy_glfw_standard_cursors(GlfwCursorSet& cursors)
{
    auto destroy_cursor = [](GLFWcursor*& cursor) {
        if (cursor)
        {
            glfwDestroyCursor(cursor);
            cursor = nullptr;
        }
    };

    destroy_cursor(cursors.text);
    destroy_cursor(cursors.pointer);
    destroy_cursor(cursors.unavailable);
    destroy_cursor(cursors.resizeNwse);
    destroy_cursor(cursors.resizeNesw);
    destroy_cursor(cursors.resizeEw);
    destroy_cursor(cursors.resizeNs);
}

GLFWcursor* glfw_cursor_for_kind(const GlfwCursorSet& cursors, UiCursorKind cursorKind)
{
    switch (cursorKind)
    {
    case UiCursorKind::eText:
        return cursors.text;
    case UiCursorKind::ePointer:
        return cursors.pointer;
    case UiCursorKind::eUnavailable:
        return cursors.unavailable;
    case UiCursorKind::eResizeNwse:
        return cursors.resizeNwse ? cursors.resizeNwse : cursors.resizeEw;
    case UiCursorKind::eResizeNesw:
        return cursors.resizeNesw ? cursors.resizeNesw : cursors.resizeEw;
    case UiCursorKind::eResizeEw:
        return cursors.resizeEw;
    case UiCursorKind::eResizeNs:
        return cursors.resizeNs;
    case UiCursorKind::eDefault:
    default:
        return nullptr;
    }
}

namespace
{
bool can_update_glfw_cursor(GLFWwindow* window)
{
    if (!window) return false;
#if defined(__APPLE__)
    if (glfw_macos_native_window_drag_active()) return false;




    double x = 0.0, y = 0.0;
    int width = 0, height = 0;
    glfwGetCursorPos(window, &x, &y);
    glfwGetWindowSize(window, &width, &height);
    if (x >= 0.0 && y >= 0.0 && x < width && y < height &&
        !glfw_window_hovered(window)) return false;
#endif
    return true;
}
}

void clear_glfw_cursor(GLFWwindow* window)
{
    if (can_update_glfw_cursor(window))
    {
        glfwSetCursor(window, nullptr);
    }
}

void set_glfw_cursor_for_kind(GLFWwindow* window, const GlfwCursorSet& cursors, UiCursorKind cursorKind)
{
    if (can_update_glfw_cursor(window))
    {
        glfwSetCursor(window, glfw_cursor_for_kind(cursors, cursorKind));
    }
}

InputModifiers input_modifiers_from_glfw(int mods)
{
    return {
        (mods & GLFW_MOD_SHIFT) != 0,
        (mods & GLFW_MOD_CONTROL) != 0,
        (mods & GLFW_MOD_ALT) != 0,
        (mods & GLFW_MOD_SUPER) != 0
    };
}

PointerButton pointer_button_from_glfw(int button)
{
    switch (button)
    {
    case GLFW_MOUSE_BUTTON_LEFT:
        return PointerButton::eLeft;
    case GLFW_MOUSE_BUTTON_RIGHT:
        return PointerButton::eRight;
    case GLFW_MOUSE_BUTTON_MIDDLE:
        return PointerButton::eMiddle;
    default:
        return PointerButton::eOther;
    }
}

UiInputAction input_action_from_glfw(int action)
{
    return action == GLFW_RELEASE ?
        UiInputAction::eRelease :
        action == GLFW_REPEAT ? UiInputAction::eRepeat : UiInputAction::ePress;
}

UiKeyMap ui_key_map_from_glfw()
{
    UiKeyMap keys;
    keys.escape = GLFW_KEY_ESCAPE;
    keys.backspace = GLFW_KEY_BACKSPACE;
    keys.deleteKey = GLFW_KEY_DELETE;
    keys.enter = GLFW_KEY_ENTER;
    keys.paste = GLFW_KEY_V;
    keys.clearLine = GLFW_KEY_U;
    keys.left = GLFW_KEY_LEFT; keys.right = GLFW_KEY_RIGHT;
    keys.up = GLFW_KEY_UP; keys.down = GLFW_KEY_DOWN;
    keys.home = GLFW_KEY_HOME; keys.end = GLFW_KEY_END;
    keys.pageUp = GLFW_KEY_PAGE_UP; keys.pageDown = GLFW_KEY_PAGE_DOWN;
    keys.selectAll = GLFW_KEY_A; keys.copy = GLFW_KEY_C; keys.cut = GLFW_KEY_X;
    keys.undo = GLFW_KEY_Z; keys.redo = GLFW_KEY_Y;
    keys.insert = GLFW_KEY_INSERT; keys.tab = GLFW_KEY_TAB; keys.killLine = GLFW_KEY_K;
#if defined(__APPLE__)
    keys.macOsBindings = true;
#endif
    return keys;
}

void set_glfw_pointer_position_query(GLFWwindow* window, GlfwPointerPositionQuery query)
{
    if (!window) return;
    if (query) pointerPositionQueries.insert_or_assign(window, std::move(query));
    else pointerPositionQueries.erase(window);
}

bool glfw_cursor_framebuffer_point(GLFWwindow* window, int renderWidth, int renderHeight, glm::vec2& point)
{

    point = glm::vec2(0.0f);
    if (!window || renderWidth <= 0 || renderHeight <= 0)
    {
        return false;
    }

    int windowWidth = 0;
    int windowHeight = 0;
    if (!glfw_window_size(window, windowWidth, windowHeight))
    {
        return false;
    }

    double cursorX = 0.0;
    double cursorY = 0.0;
    if (const auto it = pointerPositionQueries.find(window); it != pointerPositionQueries.end())
    {
        const auto position = it->second();
        if (!position) return false;
        cursorX = position->x;
        cursorY = position->y;
    }
    else
    {
        glfwGetCursorPos(window, &cursorX, &cursorY);
    }
    if (!std::isfinite(cursorX) || !std::isfinite(cursorY)) return false;


    point = {
        static_cast<float>(cursorX * static_cast<double>(renderWidth) / static_cast<double>(windowWidth)),
        static_cast<float>(cursorY * static_cast<double>(renderHeight) / static_cast<double>(windowHeight))
    };
    if (cursorX < 0.0 ||
        cursorY < 0.0 ||
        cursorX >= static_cast<double>(windowWidth) ||
        cursorY >= static_cast<double>(windowHeight))
    {
        return false;
    }

    return true;
}

#if defined(__APPLE__)



bool glfw_macos_mouse_button_pressed(int button);
#endif

namespace
{
    bool glfw_mouse_button_pressed(GLFWwindow* window, int button)
    {
        if (!window || glfwGetMouseButton(window, button) != GLFW_PRESS)
            return false;
#if defined(__APPLE__)
        return glfw_macos_mouse_button_pressed(button);
#else
        return true;
#endif
    }
}

bool glfw_left_mouse_pressed(GLFWwindow* window)
{
    return glfw_mouse_button_pressed(window, GLFW_MOUSE_BUTTON_LEFT);
}

void glfw_reconcile_ui_mouse_events(GLFWwindow* window, const UiInputState& inputState)
{
#if defined(__APPLE__)
    if (window && glfw_ui_input_has_pointer_capture(inputState) &&
        ((!glfw_left_mouse_pressed(window) &&
          glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_LEFT) == GLFW_PRESS) ||
         (!glfw_mouse_button_pressed(window, GLFW_MOUSE_BUTTON_RIGHT) &&
          glfwGetMouseButton(window, GLFW_MOUSE_BUTTON_RIGHT) == GLFW_PRESS)))
    {



        poll_glfw_events();
    }
#else
    (void)window;
    (void)inputState;
#endif
}

bool glfw_engine_render_size(const Engine* engine, int& width, int& height)
{

    if (!engine)
    {
        width = 0;
        height = 0;
        return false;
    }

    width = static_cast<int>(engine->render_width());
    height = static_cast<int>(engine->render_height());
    return width > 0 && height > 0;
}

bool glfw_ui_input_has_pointer_capture(const UiInputState& inputState)
{

    return inputState.draggedPanel != entt::null ||
        inputState.resizingPanel != entt::null ||
        inputState.activeSlider != entt::null ||
        inputState.activeScrollBar != entt::null ||
        inputState.activeStretchDynamics != entt::null ||
        inputState.pressedInputEntity != entt::null ||
        inputState.pointerInputCapture != entt::null;
}

GlfwUiPointerSample glfw_ui_pointer_sample(
    GLFWwindow* window,
    const Engine* engine,
    bool pointerEnabled)
{
    GlfwUiPointerSample sample = {};
    glfw_engine_render_size(engine, sample.renderWidth, sample.renderHeight);
    sample.hasPoint = pointerEnabled &&
        glfw_cursor_framebuffer_point(window, sample.renderWidth, sample.renderHeight, sample.point);
    return sample;
}

void glfw_update_ui_drag_inputs(
    GLFWwindow* window,
    Engine& engine,
    UiInputState& inputState,
    const GlfwUiPointerSample& pointer)
{

    const bool leftPressed = glfw_left_mouse_pressed(window);
    const bool rightPressed = glfw_mouse_button_pressed(window, GLFW_MOUSE_BUTTON_RIGHT);
    Renderer2DScene& scene = engine.renderer2d_scene();
    ui_handle_window_focus(scene, inputState, glfw_window_focused(window));
    ui_recover_pointer_button_release(scene, inputState, leftPressed, rightPressed, pointer.point);
    ui_update_text_selection_drag(scene, engine.renderer2d_font_atlas(), inputState,
        leftPressed, pointer.hasPoint, pointer.point);
    ui_update_switch_drag(scene, inputState, leftPressed, pointer.hasPoint, pointer.point);
    if (const auto* toggle = scene.registry().try_get<UiSwitchControlComponent>(inputState.pressedInputEntity);
        toggle && toggle->dragging && inputState.activeStretchDynamics != inputState.pressedInputEntity)
        ui_begin_stretch_dynamics(scene, inputState, inputState.pressedInputEntity, toggle->dragPressPoint);
    ui_update_stretch_dynamics_drag(
        scene,
        inputState,
        leftPressed,
        pointer.hasPoint,
        pointer.point);
    ui_update_panel_resize(
        scene,
        inputState,
        leftPressed,
        pointer.hasPoint,
        pointer.point,
        { static_cast<float>(pointer.renderWidth), static_cast<float>(pointer.renderHeight) });
    ui_update_slider_drag(
        scene,
        engine.renderer2d_font_atlas(),
        inputState,
        leftPressed,
        pointer.hasPoint,
        pointer.point);
    ui_update_scrollbar_drag(
        scene,
        inputState,
        leftPressed,
        pointer.hasPoint,
        pointer.point);
    ui_update_panel_drag(
        scene,
        inputState,
        leftPressed,
        pointer.hasPoint,
        pointer.point,
        { static_cast<float>(pointer.renderWidth), static_cast<float>(pointer.renderHeight) });
}

UiHoverResult glfw_update_ui_hover(
    GLFWwindow* window,
    Engine& engine,
    const GlfwCursorSet& cursors,
    UiInputState& inputState,
    const GlfwUiPointerSample& pointer,
    bool updateCursor)
{

    const UiHoverResult hover = ui_update_input_hover(
        engine.renderer2d_scene(),
        engine.renderer2d_font_atlas(),
        inputState,
        pointer.hasPoint,
        pointer.point);
    if (updateCursor)
    {
        UiCursorKind cursor = hover.cursor;
#if defined(__APPLE__)
        if (glfw_left_mouse_pressed(window))
            cursor = macos_captured_cursor_kind(engine.renderer2d_scene().registry(), inputState).value_or(cursor);
#endif
        set_glfw_cursor_for_kind(window, cursors, cursor);
    }
    return hover;
}

void glfw_update_ui_timed_controls(
    Engine& engine,
    UiInputState& inputState,
    double currentTimeSeconds)
{

    ui_update_text_input_carets(engine.renderer2d_scene(), inputState, currentTimeSeconds);
    ui_update_scrollbar_fade(engine.renderer2d_scene(), currentTimeSeconds);
    ui_tick_button_paint_fades(engine.renderer2d_scene(), currentTimeSeconds);
    ui_update_switch_animations(engine.renderer2d_scene(), currentTimeSeconds);
    ui_update_dropdown_animations(engine.renderer2d_scene());
    ui_update_slider_smoothing(engine.renderer2d_scene(), engine.renderer2d_font_atlas(), currentTimeSeconds);
    ui_update_stretch_dynamics_settling(
        engine.renderer2d_scene(),
        inputState,
        currentTimeSeconds);
    ui_refresh_liquid_thumbs(engine.renderer2d_scene());
}

UiPointerButtonInput glfw_pointer_button_input(
    GLFWwindow* window,
    int button,
    int action,
    int mods,
    int renderWidth,
    int renderHeight)
{
    UiPointerButtonInput input = {};
    input.hasPoint = glfw_cursor_framebuffer_point(window, renderWidth, renderHeight, input.point);
    input.button = pointer_button_from_glfw(button);
    input.platformButton = button;
    input.action = input_action_from_glfw(action);
    input.modifiers = input_modifiers_from_glfw(mods);
    input.timeSeconds = glfw_time_seconds();
#if defined(_WIN32)
    input.multiClickInterval = static_cast<double>(GetDoubleClickTime()) / 1000.0;
#endif
    return input;
}

UiScrollInput glfw_scroll_input(
    GLFWwindow* window,
    double xoffset,
    double yoffset,
    int renderWidth,
    int renderHeight)
{
    UiScrollInput input = {};
    input.hasPoint = glfw_cursor_framebuffer_point(window, renderWidth, renderHeight, input.point);
    input.offsetX = xoffset;
    input.offsetY = yoffset;
    return input;
}

UiKeyInput glfw_key_input(GLFWwindow* window, int key, int action, int mods)
{
    UiKeyInput input = {};
    input.key = key;
    input.action = input_action_from_glfw(action);
    input.modifiers = input_modifiers_from_glfw(mods);
    input.keys = ui_key_map_from_glfw();

    input.timeSeconds = glfw_time_seconds();
    if (window) input.writeClipboard = [window](const std::string& value) { glfwSetClipboardString(window, value.c_str()); };
    const bool paste = (input.modifiers.control || (input.keys.macOsBindings && input.modifiers.super)) && key == GLFW_KEY_V;
    if (window && action == GLFW_PRESS && (paste || (input.modifiers.shift && key == GLFW_KEY_INSERT)))
    {
        const char* clipboard = glfwGetClipboardString(window);
        if (clipboard)
        {
            input.clipboardText = clipboard;
        }
    }

    return input;
}

UiDropInput glfw_drop_input(
    GLFWwindow* window,
    int pathCount,
    const char** paths,
    int renderWidth,
    int renderHeight)
{
    UiDropInput input = {};
    input.hasPoint = glfw_cursor_framebuffer_point(window, renderWidth, renderHeight, input.point);
    if (pathCount > 0 && paths)
    {
        input.paths.reserve(static_cast<std::size_t>(pathCount));
        for (int i = 0; i < pathCount; ++i)
        {
            if (paths[i])
            {
                input.paths.emplace_back(paths[i]);
            }
        }
    }
    return input;
}

void glfw_handle_ui_pointer_button(
    GLFWwindow* window,
    Engine& engine,
    UiInputState& inputState,
    int button,
    int action,
    int mods)
{

    if (action != GLFW_PRESS && action != GLFW_RELEASE)
    {
        return;
    }

    int renderWidth = 0;
    int renderHeight = 0;
    glfw_engine_render_size(&engine, renderWidth, renderHeight);
    const UiPointerButtonInput input = glfw_pointer_button_input(
        window,
        button,
        action,
        mods,
        renderWidth,
        renderHeight);
    ui_handle_pointer_button(
        engine.renderer2d_scene(),
        engine.renderer2d_font_atlas(),
        inputState,
        input);
}

void glfw_handle_ui_scroll(
    GLFWwindow* window,
    Engine& engine,
    double xoffset,
    double yoffset)
{
    int renderWidth = 0;
    int renderHeight = 0;
    glfw_engine_render_size(&engine, renderWidth, renderHeight);
    const UiScrollInput input = glfw_scroll_input(
        window,
        xoffset,
        yoffset,
        renderWidth,
        renderHeight);
    ui_handle_scroll(engine.renderer2d_scene(), input);
}

void glfw_handle_ui_key(
    GLFWwindow* window,
    Engine& engine,
    UiInputState& inputState,
    int key,
    int action,
    int mods)
{
    if (action != GLFW_PRESS && action != GLFW_REPEAT)
    {
        return;
    }

    const UiKeyInput input = glfw_key_input(window, key, action, mods);
    ui_handle_key(
        engine.renderer2d_scene(),
        engine.renderer2d_font_atlas(),
        inputState,
        input);
}

void glfw_handle_ui_char(
    Engine& engine,
    UiInputState& inputState,
    unsigned int codepoint)
{
    ui_append_text_input(
        engine.renderer2d_scene(),
        engine.renderer2d_font_atlas(),
        inputState,
        codepoint,
        glfw_time_seconds());
}

void glfw_handle_ui_drop(
    GLFWwindow* window,
    Engine& engine,
    int pathCount,
    const char** paths)
{
    int renderWidth = 0;
    int renderHeight = 0;
    glfw_engine_render_size(&engine, renderWidth, renderHeight);
    const UiDropInput input = glfw_drop_input(
        window,
        pathCount,
        paths,
        renderWidth,
        renderHeight);
    ui_handle_drop(engine.renderer2d_scene(), input);
}

bool update_glfw_mouse_passthrough(
    GLFWwindow* window,
    bool requested,
    bool& enabled,
    Renderer2DScene& scene,
    int renderWidth,
    int renderHeight,
    const UiInputState& inputState)
{
#ifdef GLFW_MOUSE_PASSTHROUGH
    if (!requested || !window)
    {
        if (window && enabled)
        {
            set_glfw_mouse_passthrough(window, false);
        }
        enabled = false;
        return false;
    }

    if (inputState.draggedPanel != entt::null || inputState.resizingPanel != entt::null)
    {
        if (enabled)
        {
            set_glfw_mouse_passthrough(window, false);
            enabled = false;
        }
        return false;
    }

    glm::vec2 point(0.0f);
    const bool hasPoint = glfw_cursor_framebuffer_point(window, renderWidth, renderHeight, point);
    const bool shouldPassThrough = hasPoint && !scene.hit_test(point);
    if (shouldPassThrough != enabled)
    {
        set_glfw_mouse_passthrough(window, shouldPassThrough);
        enabled = shouldPassThrough;
    }
    return enabled;
#else
    (void)window;
    (void)requested;
    (void)scene;
    (void)renderWidth;
    (void)renderHeight;
    (void)inputState;
    enabled = false;
    return false;
#endif
}
