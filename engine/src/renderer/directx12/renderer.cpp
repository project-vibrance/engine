// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "renderer.h"
#include "../common/backdrop_regions.h"
#include "../../platform/win32/renderer_policy.h"
#include "../../platform/win32/renderer_recovery.h"
#include "../../platform/win32/windows_version.h"
#include <vibranceUI/core/logger.h>
#include <vibranceUI/core/windows_renderer_startup.h>
#include <algorithm>
#include <atomic>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <cwchar>
#include <optional>
#include <stdexcept>

#ifndef WS_EX_NOREDIRECTIONBITMAP
#define WS_EX_NOREDIRECTIONBITMAP 0x00200000L
#endif

namespace
{
std::atomic<std::optional<RenderBackend>> renderBackendPreference;

std::optional<RenderBackend> render_backend_override() noexcept
{
    wchar_t value[16] {};
    const auto length = GetEnvironmentVariableW(L"VIBRANCE_RENDER_BACKEND", value, static_cast<DWORD>(std::size(value)));
    if (length == 6u && _wcsicmp(value, L"vulkan") == 0) return RenderBackend::eVulkan;
    if (length == 9u && _wcsicmp(value, L"directx12") == 0) return RenderBackend::eDirectX12;
    return std::nullopt;
}
}

void set_render_backend_preference(RenderBackend backend) noexcept
{
    if (backend == RenderBackend::eVulkan || backend == RenderBackend::eDirectX12)
        renderBackendPreference.store(backend, std::memory_order_relaxed);
}

RenderBackend configured_render_backend() noexcept
{
    if (vibrance::win32::using_vulkan_after_directx_failure() || vibrance::win32::directx_startup_recovery_requested())
        return RenderBackend::eVulkan;
    return vibrance::win32::select_render_backend(renderBackendPreference.load(std::memory_order_relaxed),
        render_backend_override());
}

namespace vibrance::renderer::directx12
{
namespace
{
constexpr auto unordered = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

bool use_composition_readback()
{
    const char* forceUpload = std::getenv("VIBRANCE_FORCE_COMPOSITION_HOST_UPLOAD");
    return !vibrance::win32::supports_shared_directx_composition(vibrance::win32::windows_build_number()) ||
        (forceUpload && std::strcmp(forceUpload, "0") != 0);
}

glm::uvec2 render_size(glm::uvec2 size, uint32_t maximum)
{
    const auto pixels = static_cast<uint64_t>(size.x) * size.y;
    if (!maximum || pixels <= maximum) return size;
    const double scale = std::sqrt(static_cast<double>(maximum) / static_cast<double>(pixels));
    return { std::max(1u, static_cast<uint32_t>(std::round(size.x * scale))),
        std::max(1u, static_cast<uint32_t>(std::round(size.y * scale))) };
}

uint32_t monitor_rate(HWND window)
{
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    MONITORINFOEXW info {};
    info.cbSize = sizeof(info);
    DEVMODEW mode {};
    mode.dmSize = sizeof(mode);
    if (!monitor || !GetMonitorInfoW(monitor, &info) ||
        !EnumDisplaySettingsW(info.szDevice, ENUM_CURRENT_SETTINGS, &mode) || mode.dmDisplayFrequency < 30u)
        return 60u;
    return std::clamp<uint32_t>(mode.dmDisplayFrequency, 30u, 360u);
}
}

Renderer::Renderer(const EngineCreateInfo& info)
    : wantedSize(info.framebufferWidth, info.framebufferHeight), maxRenderPixels(info.maxRenderPixels),
      frameRate(std::min(info.targetFrameRate, 1000u)), window(static_cast<HWND>(info.nativeWindowHandle)),
      requestedPresentation(info.presentationBackend), presentMode(info.presentMode),
      transparent(info.transparentFramebuffer), audioEngine(info.enableAudio)
{
    const auto size = render_size(wantedSize, maxRenderPixels);
    extent = { size.x, size.y };
    try
    {
        if (!window) throw std::invalid_argument("DirectX 12 requires a Win32 window handle.");
        gpu.initialise(window, info.msaaSamples);
        auto windowPipelines = gpu.prepare_window_pipelines();
        if (wantedSize.x && wantedSize.y)
        {
            const LogOperation presentation("DirectX 12 presentation initialisation");
            rebuild_targets();
        }
        else refreshRate = monitor_rate(window);
        initialised = true;
        if (!info.defaultRenderer2DFontPath.empty())
            load_font(info.defaultRenderer2DFontPath, info.defaultRenderer2DFontOptions, true);
        else if (const auto path = renderer2d_primary_font_for_locale(std::filesystem::path {}, Engine::shared_locale());
            !path.empty())
            load_font(path, {}, true);
        if (windowPipelines.valid()) windowPipelines.get();
        if (size.x && size.y && use_composition_readback())
        {
            const LogOperation firstFrame("DirectX 12 startup frame");
            draw();
            if (ready())
            {
                gpu.drain();
                poll_pending_presentation();
            }
        }
    }
    catch (const std::exception& error)
    {
        presentation_failed(error);
    }
    firstFramePending = ready();
}

Renderer::~Renderer()
{
    try { gpu.drain(); } catch (...) {}
    if (compositionTarget)
    {
        compositionTarget->SetRoot(nullptr);
        compositionDevice->Commit();
    }
    if (changedRedirection && IsWindow(window))
        SetWindowLongPtrW(window, GWL_EXSTYLE, GetWindowLongPtrW(window, GWL_EXSTYLE) & ~WS_EX_NOREDIRECTIONBITMAP);
}

PresentationBackend Renderer::presentation_backend() const
{
    if (composition.available()) return PresentationBackend::eWindowsCompositionD3D11;
    if (compositionTarget && requestedPresentation == PresentationBackend::eWindowsCompositionD3D12)
        return PresentationBackend::eWindowsCompositionD3D12;
    return PresentationBackend::eNative;
}

bool Renderer::system_backdrop_available() const
{
    return composition.available() && system_backdrop_platform_supported();
}

void Renderer::initialise_output()
{
    if (requestedPresentation != PresentationBackend::eNative)
    {
        const auto luid = gpu.device->GetAdapterLuid();
        if (composition.initialise_cpu(window, luid.LowPart, luid.HighPart, wantedSize.x, wantedSize.y,
            static_cast<uint32_t>(compositionSources.size()), transparent))
            return;
    }

    DXGI_SWAP_CHAIN_DESC1 description {};
    description.Width = wantedSize.x;
    description.Height = wantedSize.y;
    description.Format = colourFormat;
    description.SampleDesc.Count = 1u;
    description.BufferUsage = DXGI_USAGE_RENDER_TARGET_OUTPUT;
    description.BufferCount = frameCount;
    description.Scaling = DXGI_SCALING_STRETCH;
    description.SwapEffect = transparent ? DXGI_SWAP_EFFECT_FLIP_SEQUENTIAL : DXGI_SWAP_EFFECT_FLIP_DISCARD;
    description.AlphaMode = transparent ? DXGI_ALPHA_MODE_PREMULTIPLIED : DXGI_ALPHA_MODE_IGNORE;
    ComPtr<IDXGISwapChain1> created;
    if (transparent)
    {
        const LONG_PTR style = GetWindowLongPtrW(window, GWL_EXSTYLE);
        if (!(style & WS_EX_NOREDIRECTIONBITMAP))
        {
            SetWindowLongPtrW(window, GWL_EXSTYLE, style | WS_EX_NOREDIRECTIONBITMAP);
            changedRedirection = true;
        }
        check(gpu.factory->CreateSwapChainForComposition(gpu.queue.Get(), &description, nullptr, created.GetAddressOf()),
            "Create DirectX 12 composition swapchain");
        check(DCompositionCreateDevice(nullptr, IID_PPV_ARGS(compositionDevice.GetAddressOf())), "Create DirectComposition device");
        check(compositionDevice->CreateTargetForHwnd(window, TRUE, compositionTarget.GetAddressOf()), "Create DirectComposition target");
        check(compositionDevice->CreateVisual(compositionVisual.GetAddressOf()), "Create DirectComposition visual");
        check(compositionVisual->SetContent(created.Get()), "Set DirectComposition swapchain");
        check(compositionTarget->SetRoot(compositionVisual.Get()), "Set DirectComposition root");
        check(compositionDevice->Commit(), "Commit DirectComposition visual");
    }
    else
    {
        description.Flags = gpu.tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;
        check(gpu.factory->CreateSwapChainForHwnd(gpu.queue.Get(), window, &description, nullptr, nullptr, created.GetAddressOf()),
            "Create DirectX 12 window swapchain");
        gpu.factory->MakeWindowAssociation(window, DXGI_MWA_NO_ALT_ENTER);
    }
    check(created.As(&swapchain), "Get DirectX 12 swapchain interface");
}

Texture Renderer::storage(DXGI_FORMAT format) const
{
    return gpu.texture(extent.width, extent.height, format, D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS, unordered);
}

void Renderer::rebuild_targets()
{
    gpu.drain();
    pendingFence = 0u;
    nativePresentPending = uploaded = false;
    if (composition.available())
    {
        if (!composition.resize({}, {}, wantedSize.x, wantedSize.y))
        {
            composition.shutdown({});
            initialise_output();
        }
    }
    else if (swapchain)
    {
        for (auto& buffer : backBuffers) buffer = {};
        const UINT flags = !transparent && gpu.tearing ? DXGI_SWAP_CHAIN_FLAG_ALLOW_TEARING : 0u;
        check(swapchain->ResizeBuffers(frameCount, wantedSize.x, wantedSize.y, colourFormat, flags), "Resize DirectX 12 swapchain");
    }
    else
        initialise_output();

    const bool firstOutput = !outputSize.x;
    outputSize = wantedSize;
    const auto size = render_size(outputSize, maxRenderPixels);
    extent = { size.x, size.y };
    dynamicColour = storage();
    cachedColour = storage();
    output = storage();
    temporary = blurSurface = foregroundSource = mediaBlur = {};
    hosted = hostedMSAA = hostedDepth = externalBackdrop = scaledOutput = {};
    compositionSources = {};
    sharedComposition = composition.available() && !use_composition_readback() && bind_shared_composition_sources();
    if (composition.available() && firstOutput)
        Logger::fetch_logger()->info(sharedComposition ? "DirectX 12 Composition uses shared GPU textures." :
            "DirectX 12 Composition uses GPU readback.");
    readback.Reset();
    if (composition.available() && !sharedComposition)
    {
        if (size != outputSize)
            scaledOutput = gpu.texture(outputSize.x, outputSize.y, colourFormat,
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET, D3D12_RESOURCE_STATE_RENDER_TARGET);
        const auto description = scaledOutput.resource ? scaledOutput.resource->GetDesc() : output.resource->GetDesc();
        uint64_t bytes = 0u;
        gpu.device->GetCopyableFootprints(&description, 0u, 1u, 0u, &readbackFootprint, nullptr, nullptr, &bytes);
        readback = gpu.buffer(bytes, D3D12_HEAP_TYPE_READBACK, D3D12_RESOURCE_STATE_COPY_DEST);
    }
    else if (swapchain)
    {
        for (uint32_t index = 0u; index < backBuffers.size(); ++index)
            check(swapchain->GetBuffer(index, IID_PPV_ARGS(backBuffers[index].resource.GetAddressOf())), "Get DirectX 12 back buffer");
    }
    appliedRegions.clear();
    frameRegions.clear();
    compositionIndex = 0u;
    refreshRate = monitor_rate(window);
    recording = {};
    scene.mark_dirty();
    presentedGeneration = UINT64_MAX;
    resized = false;
}

void Renderer::resize(uint32_t width, uint32_t height)
{
    if (wantedSize == glm::uvec2(width, height)) return;
    wantedSize = { width, height };
    const auto size = render_size(wantedSize, maxRenderPixels);
    extent = { size.x, size.y };
    resized = true;
}

int Renderer::update_timing(double time)
{
    ++timingFrames;
    const double elapsed = time - lastTiming;
    if (elapsed < 1.0) return 0;
    const auto rate = std::max(1, static_cast<int>(timingFrames / elapsed));
    timingFrames = 0u;
    lastTiming = time;
    return rate;
}

bool Renderer::set_present_mode(RendererPresentMode mode)
{
    const auto modes = available_present_modes();
    if (mode != RendererPresentMode::eAuto && std::ranges::find(modes, mode) == modes.end()) return false;
    presentMode = mode;
    nextFrame = {};
    return true;
}

RendererPresentMode Renderer::active_present_mode() const
{
    if (presentMode == RendererPresentMode::eFifo) return presentMode;
    if (!transparent && !composition.available() && gpu.tearing &&
        (presentMode == RendererPresentMode::eImmediate || presentMode == RendererPresentMode::eFifoRelaxed))
        return presentMode;
    return RendererPresentMode::eMailbox;
}

std::vector<RendererPresentMode> Renderer::available_present_modes() const
{
    std::vector<RendererPresentMode> modes { RendererPresentMode::eMailbox, RendererPresentMode::eFifo };
    if (!transparent && !composition.available() && gpu.tearing)
    {
        modes.push_back(RendererPresentMode::eImmediate);
        modes.push_back(RendererPresentMode::eFifoRelaxed);
    }
    return modes;
}

void Renderer::set_target_frame_rate(uint32_t rate)
{
    frameRate = std::min(rate, 1000u);
    nextFrame = {};
}

uint32_t Renderer::recommended_ui_update_rate() const
{
    if (externallyPacedFrameActive) return externallyPacedFrameRate;
    return frameRate ? frameRate : refreshRate;
}

void Renderer::presentation_failed(const std::exception& error)
{
    gpu.abandon();
    gpu.log_diagnostics();
    initialised = false;
    pendingFence = 0u;
    nativePresentPending = false;
    failureReason = error.what();
    Logger::fetch_logger()->error("DirectX 12: " + failureReason);
    if (firstFramePending) vibrance::win32::signal_directx_first_frame_failure();
}

bool Renderer::bind_shared_composition_sources()
{
    struct SharedHandles
    {
        std::array<HANDLE, 2u> handles {};
        ~SharedHandles() { for (HANDLE handle : handles) if (handle) CloseHandle(handle); }
    } shared;
    std::array<Texture, 2u> targets;
    try
    {
        for (size_t index = 0u; index < targets.size(); ++index)
        {
            targets[index] = gpu.texture(outputSize.x, outputSize.y, DXGI_FORMAT_B8G8R8A8_UNORM,
                D3D12_RESOURCE_FLAG_ALLOW_RENDER_TARGET | D3D12_RESOURCE_FLAG_ALLOW_SIMULTANEOUS_ACCESS,
                D3D12_RESOURCE_STATE_COMMON, 1u, 1u, D3D12_HEAP_FLAG_SHARED);
            check(gpu.device->CreateSharedHandle(targets[index].resource.Get(), nullptr, GENERIC_ALL, nullptr,
                &shared.handles[index]), "Share DirectX 12 Composition texture");
        }
        if (!composition.set_shared_sources(shared.handles)) return false;
        compositionSources = std::move(targets);
        return true;
    }
    catch (const std::exception& error)
    {
        Logger::fetch_logger()->warning(error.what());
        return false;
    }
}

void Renderer::prepare_composition()
{
    if (sharedComposition)
    {
        auto& source = compositionSources[compositionIndex];
        gpu.blit(output, source);
        gpu.transition(source, D3D12_RESOURCE_STATE_COMMON);
        return;
    }
    auto* source = &output;
    if (scaledOutput.resource)
    {
        gpu.blit(output, scaledOutput);
        source = &scaledOutput;
    }
    const auto previous = source->state;
    gpu.transition(*source, D3D12_RESOURCE_STATE_COPY_SOURCE);
    D3D12_TEXTURE_COPY_LOCATION from {}, to {};
    from.pResource = source->resource.Get();
    from.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
    to.pResource = readback.Get();
    to.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
    to.PlacedFootprint = readbackFootprint;
    gpu.commands->CopyTextureRegion(&to, 0u, 0u, 0u, &from, nullptr);
    gpu.transition(*source, previous);
}

void Renderer::present_native()
{
    const auto active = active_present_mode();
    const bool relaxedLate = active == RendererPresentMode::eFifoRelaxed && Clock::now() > nextFrame;
    const bool immediate = active == RendererPresentMode::eImmediate || relaxedLate;
    const bool synchronise = active == RendererPresentMode::eFifo || (active == RendererPresentMode::eFifoRelaxed && !immediate);
    const HRESULT result = swapchain->Present(synchronise ? 1u : 0u,
        DXGI_PRESENT_DO_NOT_WAIT | (immediate ? DXGI_PRESENT_ALLOW_TEARING : 0u));
    nativePresentPending = result == DXGI_ERROR_WAS_STILL_DRAWING;
    if (!nativePresentPending)
    {
        check(result, "Present DirectX 12 swapchain");
        gpu.signal();
        if (result == S_OK) firstFramePending = false;
    }
}

bool Renderer::poll_pending_presentation()
{
    if (!ready() || resized) return false;
    std::optional<vibrance::win32::DirectXStartupSignal> startup;
    if (firstFramePending) startup.emplace();
    try
    {
        gpu.release_completed_resources();
        if (nativePresentPending) present_native();
        if (!pendingFence) return nativePresentPending;
        if (!gpu.complete(pendingFence)) return true;
        if (!sharedComposition && !uploaded)
        {
            if (!composition.acquire(compositionIndex)) return true;
            const D3D12_RANGE reads { 0u, static_cast<SIZE_T>(readback->GetDesc().Width) };
            void* bytes = nullptr;
            check(readback->Map(0u, &reads, &bytes), "Map DirectX 12 Composition readback");
            uploaded = composition.upload(compositionIndex, bytes, outputSize.x, outputSize.y, readbackFootprint.Footprint.RowPitch);
            const D3D12_RANGE noWrites {};
            readback->Unmap(0u, &noWrites);
            if (!uploaded) throw std::runtime_error("Windows Composition rejected the DirectX 12 frame upload.");
        }
        const glm::uvec4 full { 0u, 0u, outputSize.x, outputSize.y };
        const bool unscaled = outputSize == glm::uvec2(extent.width, extent.height);
        if (!std::ranges::equal(frameRegions, appliedRegions, same_backdrop_region) && composition.set_regions(frameRegions))
            appliedRegions = frameRegions;
        const auto result = composition.present(compositionIndex, active_present_mode() == RendererPresentMode::eFifo,
            unscaled ? recording.contentBounds : full, unscaled ? recording.damageBounds : full);
        if (result == CompositionPresenter::PresentResult::eDeferred) return true;
        pendingFence = 0u;
        uploaded = false;
        if (result == CompositionPresenter::PresentResult::eFailed)
        {
            composition.shutdown({});
            resized = true;
        }
        else firstFramePending = false;
        compositionIndex = (compositionIndex + 1u) % static_cast<uint32_t>(compositionSources.size());
    }
    catch (const std::exception& error)
    {
        presentation_failed(error);
    }
    return false;
}

void Renderer::draw()
{
    RendererDrawActivity activity;
    std::optional<vibrance::win32::DirectXStartupSignal> startup;
    if (firstFramePending && ready() && wantedSize.x && wantedSize.y) startup.emplace();
    try
    {
        reap_cancelled_uploads();
        if (!ready() || !wantedSize.x || !wantedSize.y)
        {
            activity.settled = true;
            return;
        }
        if (resized) rebuild_targets();
        if (poll_pending_presentation() || resized) return;
        const auto clock = Clock::now();
        const double now = std::chrono::duration<double>(clock - start).count();
        if (presentedGeneration == scene.frame_generation() &&
            !scene.requires_continuous_redraw_since(now, presentedTime, presentedGeneration))
        {
            activity.settled = true;
            return;
        }
        if (!externallyPacedFrameActive && clock < nextFrame) return;
        if (sharedComposition && !composition.acquire(compositionIndex)) return;
        ensure_glyphs();
        if (!gpu.begin(false)) return;
        nextFrame = clock + std::chrono::nanoseconds(1000000000u / recommended_ui_update_rate());
        render_scene(now);
        if (composition.available())
        {
            if (system_backdrop_available())
                frameRegions = collect_backdrop_regions(scene, now, { extent.width, extent.height }, outputSize);
            prepare_composition();
            pendingFence = gpu.submit();
        }
        else
        {
            auto& buffer = backBuffers[swapchain->GetCurrentBackBufferIndex()];
            gpu.blit(output, buffer);
            gpu.transition(buffer, D3D12_RESOURCE_STATE_PRESENT);
            gpu.submit();
            present_native();
        }
        presentedGeneration = scene.frame_generation();
        presentedTime = now;
    }
    catch (const std::exception& error)
    {
        presentation_failed(error);
    }
}
}

std::unique_ptr<vibrance::renderer::RendererBackend> vibrance::renderer::make_directx12_renderer(const EngineCreateInfo& info)
{
    return std::make_unique<directx12::Renderer>(info);
}
