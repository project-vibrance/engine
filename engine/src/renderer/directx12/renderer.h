// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "device.h"
#include "../common/renderer_backend.h"
#include "../../platform/composition_presenter.h"
#include <vibranceUI/renderer/common/detail/scene_recording_state.h>
#include <chrono>
#include <dcomp.h>
#include <unordered_set>

namespace vibrance::renderer::directx12
{
class Renderer final : public RendererBackend
{
public:
    explicit Renderer(const EngineCreateInfo& info);
    ~Renderer() override;
    void draw() override;
    bool poll_pending_presentation() override;
    int update_timing(double time) override;
    bool set_present_mode(RendererPresentMode mode) override;
    RendererPresentMode present_mode_preference() const override { return presentMode; }
    RendererPresentMode active_present_mode() const override;
    std::vector<RendererPresentMode> available_present_modes() const override;
    void set_target_frame_rate(uint32_t rate) override;
    uint32_t target_frame_rate() const override { return frameRate; }
    uint32_t recommended_ui_update_rate() const override;
    void resize(uint32_t width, uint32_t height) override;
    Model3DHandle load_model_3d(const std::filesystem::path& path) override;
    Media2DHandle load_media_2d(const std::filesystem::path& path, const Media2DLoadOptions& options) override;
    Media2DUploadResult upload_media_2d(const PreparedMedia2D& prepared, uint32_t maxFrameUploads) override;
    void cancel_media_2d_upload(const PreparedMedia2D& prepared) override;
    AudioClipHandle load_audio_clip(const std::filesystem::path& path) override { return audioEngine.load_clip(path); }
    AudioEngine& audio() override { return audioEngine; }
    const AudioEngine& audio() const override { return audioEngine; }
    bool load_renderer2d_font(const std::filesystem::path& path) override { return load_renderer2d_font(path, {}); }
    bool load_renderer2d_font(const std::filesystem::path& path, const Renderer2DFontAtlasLoadOptions& options) override;
    bool load_localisation_directory(const std::filesystem::path& directory) override;
    bool load_localisation_directories(const std::vector<std::filesystem::path>& directories) override;
    bool set_locale(const std::string& locale) override;
    std::string locale() const override { return localiser.locale(); }
    std::string resolve_text(const Text& text) const override { return localiser.resolve(text); }
    RenderBackend render_backend() const override { return RenderBackend::eDirectX12; }
    PresentationBackend presentation_backend() const override;
    bool system_backdrop_available() const override;
    bool ready() const override { return initialised; }
    std::string vulkan_api_version() const override { return {}; }
    std::string graphics_api_version() const override { return "12"; }
    std::string_view failure_reason() const override { return failureReason; }
    void refresh_localised_texts() override;
    Localisation& localisation() override { return localiser; }
    const Localisation& localisation() const override { return localiser; }
    bool set_external_backdrop_rgba(uint32_t width, uint32_t height, const unsigned char* rgba, std::size_t count) override;
    void clear_external_backdrop() override;
    uint32_t render_width() const override { return extent.width; }
    uint32_t render_height() const override { return extent.height; }
    Renderer2DScene& renderer2d_scene() override { return scene; }
    const Renderer2DScene& renderer2d_scene() const override { return scene; }
    Renderer2DFontAtlas& renderer2d_font_atlas() override { return font; }
    const Renderer2DFontAtlas& renderer2d_font_atlas() const override { return font; }

private:
    struct SceneCommands;
    struct Model
    {
        struct Range
        {
            uint32_t first, count;
            std::array<Texture*, 5> textures;
            std::array<Sampler, 5> samplers;
        };
        ComPtr<ID3D12Resource> buffer;
        uint32_t vertices = 0;
        std::vector<std::unique_ptr<Texture>> textures;
        std::vector<Range> ranges;
    };
    struct Media
    {
        Media2DHandle handle;
        std::vector<Texture> frames;
        uint64_t fence = 0u;
        size_t reserved = 0u;
        bool cancelled = false;
    };

    void initialise_output();
    void rebuild_targets();
    bool bind_shared_composition_sources();
    void prepare_composition();
    void present_native();
    void presentation_failed(const std::exception& error);
    bool load_font(const std::filesystem::path& path, const Renderer2DFontAtlasLoadOptions& options, bool explicitRequest);
    void ensure_glyphs();
    void reap_cancelled_uploads();
    void render_scene(double now);
    Texture storage(DXGI_FORMAT format = colourFormat) const;

    using Clock = std::chrono::steady_clock;
    struct { uint32_t width = 0u, height = 0u; } extent;
    glm::uvec2 outputSize { 0u }, wantedSize { 0u };
    uint32_t maxRenderPixels = 0u, frameRate = 0u, refreshRate = 60u;
    Clock::time_point start = Clock::now(), nextFrame {};
    HWND window;
    PresentationBackend requestedPresentation;
    RendererPresentMode presentMode;
    bool transparent, initialised = false, resized = true, changedRedirection = false;
    double lastTiming = 0.0, presentedTime = 0.0;
    uint32_t timingFrames = 0u;
    uint64_t presentedGeneration = UINT64_MAX;
    AudioEngine audioEngine;
    Localisation localiser;
    Renderer2DScene scene;
    Renderer2DFontAtlas font;
    Renderer2DRecordingState recording;
    Device gpu;
    std::string failureReason;
    CompositionPresenter composition;
    std::vector<SystemBackdropRegion> appliedRegions, frameRegions;
    ComPtr<IDXGISwapChain3> swapchain;
    ComPtr<IDCompositionDevice> compositionDevice;
    ComPtr<IDCompositionTarget> compositionTarget;
    ComPtr<IDCompositionVisual> compositionVisual;
    std::array<Texture, frameCount> backBuffers;
    std::array<Texture, 2u> compositionSources;
    Texture dynamicColour, cachedColour, temporary, blurSurface, output, foregroundSource, mediaBlur;
    Texture fontTexture, externalBackdrop, hosted, hostedMSAA, hostedDepth, scaledOutput;
    ComPtr<ID3D12Resource> readback;
    D3D12_PLACED_SUBRESOURCE_FOOTPRINT readbackFootprint {};
    uint64_t pendingFence = 0u;
    uint32_t compositionIndex = 0u;
    bool uploaded = false, sharedComposition = false;
    bool nativePresentPending = false;
    bool firstFramePending = false;
    std::filesystem::path fontPath;
    Renderer2DFontAtlasLoadOptions fontOptions;
    uint64_t scannedGeneration = UINT64_MAX;
    std::unordered_set<uint32_t> attemptedGlyphs;
    std::unordered_map<entt::entity, std::string> checkedText;
    std::unordered_map<uint32_t, Model> models;
    std::unordered_map<uint32_t, Media> media;
    std::unordered_map<std::string, uint32_t> modelCache, mediaCache;
    std::unordered_map<std::string, Media> pendingMedia;
    size_t reservedMediaBytes = 0u;
    uint32_t nextModel = 1u, nextMedia = 1u;
};
}
