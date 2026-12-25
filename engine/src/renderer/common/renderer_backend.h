// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/renderer/renderer.h>

namespace vibrance::renderer
{
class RendererBackend
{
public:
    virtual ~RendererBackend() = default;
    virtual void draw() = 0;
    virtual bool poll_pending_presentation() = 0;
    virtual int update_timing(double currentTimeSeconds) = 0;
    virtual bool set_present_mode(RendererPresentMode mode) = 0;
    virtual RendererPresentMode present_mode_preference() const = 0;
    virtual RendererPresentMode active_present_mode() const = 0;
    virtual std::vector<RendererPresentMode> available_present_modes() const = 0;
    virtual void set_target_frame_rate(uint32_t frameRate) = 0;
    virtual uint32_t target_frame_rate() const = 0;
    virtual uint32_t recommended_ui_update_rate() const = 0;
    virtual void resize(uint32_t width, uint32_t height) = 0;
    virtual Model3DHandle load_model_3d(const std::filesystem::path& path) = 0;
    virtual Media2DHandle load_media_2d(const std::filesystem::path& path, const Media2DLoadOptions& options) = 0;
    virtual Media2DUploadResult upload_media_2d(const PreparedMedia2D& prepared, uint32_t maxFrameUploads) = 0;
    virtual void cancel_media_2d_upload(const PreparedMedia2D& prepared) = 0;
    virtual AudioClipHandle load_audio_clip(const std::filesystem::path& path) = 0;
    virtual AudioEngine& audio() = 0;
    virtual const AudioEngine& audio() const = 0;
    virtual bool load_renderer2d_font(const std::filesystem::path& path) = 0;
    virtual bool load_renderer2d_font(const std::filesystem::path& path, const Renderer2DFontAtlasLoadOptions& options) = 0;
    virtual bool load_localisation_directory(const std::filesystem::path& directory) = 0;
    virtual bool load_localisation_directories(const std::vector<std::filesystem::path>& directories) = 0;
    virtual bool set_locale(const std::string& locale) = 0;
    virtual std::string locale() const = 0;
    virtual std::string resolve_text(const Text& text) const = 0;
    virtual RenderBackend render_backend() const = 0;
    virtual PresentationBackend presentation_backend() const = 0;
    virtual bool system_backdrop_available() const = 0;
    virtual bool ready() const = 0;
    virtual std::string vulkan_api_version() const = 0;
    virtual void refresh_localised_texts() = 0;
    virtual Localisation& localisation() = 0;
    virtual const Localisation& localisation() const = 0;
    virtual bool set_external_backdrop_rgba(uint32_t width, uint32_t height, const unsigned char* rgba, std::size_t byteCount) = 0;
    virtual void clear_external_backdrop() = 0;
    virtual uint32_t render_width() const = 0;
    virtual uint32_t render_height() const = 0;
    virtual Renderer2DScene& renderer2d_scene() = 0;
    virtual const Renderer2DScene& renderer2d_scene() const = 0;
    virtual Renderer2DFontAtlas& renderer2d_font_atlas() = 0;
    virtual const Renderer2DFontAtlas& renderer2d_font_atlas() const = 0;
    virtual std::string graphics_api_version() const { return vulkan_api_version(); }
    virtual std::string_view failure_reason() const { return {}; }
};

#if defined(_WIN32)
std::unique_ptr<RendererBackend> make_directx12_renderer(const EngineCreateInfo& info);
#endif
    inline thread_local bool rendererDrawSeen = false;
    inline thread_local bool allRendererDrawsSettled = true;
    inline thread_local bool rendererHostUsesIdleEventWait = false;
    inline thread_local bool externallyPacedFrameActive = false;
    inline thread_local uint32_t externallyPacedFrameRate = 60u;

    struct RendererDrawActivity
    {
        bool settled = false;

        RendererDrawActivity()
        {
            rendererDrawSeen = true;
        }

        ~RendererDrawActivity()
        {
            allRendererDrawsSettled &= settled;
        }
    };
}
