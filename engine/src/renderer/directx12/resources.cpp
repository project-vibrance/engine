// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "renderer.h"
#include "../common/decoded_media.h"
#include "../common/decoded_model.h"
#include <vibranceUI/core/logger.h>
#include <vibranceUI/core/path_utf8.h>
#include <vibranceUI/ui/layout_direction.h>
#include <vibranceUI/ui/text.h>
#include <algorithm>
#include <limits>

namespace vibrance::renderer::directx12
{
namespace
{
constexpr size_t mediaUploadLimit = 192u * 1024u * 1024u;
constexpr size_t maxPendingMedia = 8u;

std::string model_key(const std::filesystem::path& path)
{
    std::error_code error;
    const auto modified = std::filesystem::last_write_time(path, error);
    return vibrance::path_utf8(std::filesystem::absolute(path).lexically_normal()) + "|" +
        (error ? std::string {} : std::to_string(static_cast<int64_t>(modified.time_since_epoch().count())));
}
}

Model3DHandle Renderer::load_model_3d(const std::filesystem::path& path)
{
    if (!ready()) return {};
    try
    {
        const auto key = model_key(path);
        if (const auto found = modelCache.find(key); found != modelCache.end())
            return { found->second, 0u, models.at(found->second).vertices / 3u };
        const auto source = decode_model(path);
        if (source.vertices.empty() || source.vertices.size() > UINT32_MAX / sizeof(Vertex)) return {};
        gpu.prepare_model_pipeline();
        Model model;
        model.vertices = static_cast<uint32_t>(source.vertices.size());
        gpu.begin(true);
        model.buffer = gpu.upload_vertices(std::as_bytes(std::span(source.vertices)));
        const auto upload = [&](uint32_t width, uint32_t height, std::span<const unsigned char> bytes, bool srgb, bool mips) {
            model.textures.push_back(std::make_unique<Texture>(gpu.upload_texture(width, height, bytes, srgb, mips)));
            return model.textures.back().get();
        };
        constexpr std::array<unsigned char, 4> white { 255u, 255u, 255u, 255u };
        constexpr std::array<unsigned char, 4> normals { 128u, 128u, 255u, 255u };
        auto* colour = upload(1u, 1u, white, true, false);
        auto* linear = upload(1u, 1u, white, false, false);
        auto* normal = upload(1u, 1u, normals, false, false);
        const std::array<Texture*, 5> fallback { colour, normal, linear, linear, colour };
        std::vector<std::array<Texture*, 2>> images(source.images.size());
        for (const auto& range : source.ranges)
        {
            Model::Range draw { range.firstVertex, range.vertexCount, fallback, {} };
            for (size_t slot = 0u; slot < draw.textures.size(); ++slot)
            {
                const size_t index = range.textureIndices[slot];
                if (index >= source.textures.size()) continue;
                const auto& texture = source.textures[index];
                if (texture.imageIndex >= source.images.size()) continue;
                const auto& sourceImage = source.images[texture.imageIndex];
                if (sourceImage.rgba.empty()) continue;
                const bool srgb = slot == 0u || slot == 4u;
                auto*& target = images[texture.imageIndex][srgb ? 1u : 0u];
                if (!target) target = upload(sourceImage.width, sourceImage.height, sourceImage.rgba, srgb, true);
                draw.textures[slot] = target;
                draw.samplers[slot] = { texture.minFilter, texture.magFilter, texture.wrapS, texture.wrapT };
            }
            model.ranges.push_back(std::move(draw));
        }
        if (model.ranges.empty()) model.ranges.push_back({ 0u, model.vertices, fallback, {} });
        gpu.submit();
        const uint32_t id = nextModel++, triangles = model.vertices / 3u;
        models.emplace(id, std::move(model));
        try { modelCache.emplace(key, id); } catch (...) { models.erase(id); throw; }
        scene.mark_dirty();
        return { id, 0u, triangles };
    }
    catch (const std::exception& error)
    {
        gpu.abandon();
        Logger::fetch_logger()->warning(std::string("DirectX 12 model upload: ") + error.what());
        return {};
    }
}

Media2DHandle Renderer::load_media_2d(const std::filesystem::path& path, const Media2DLoadOptions& options)
{
    if (!ready()) return {};
    const auto key = media_2d_cache_key(path, options);
    if (const auto found = mediaCache.find(key); found != mediaCache.end()) return media.at(found->second).handle;
    const auto prepared = prepare_media_2d(path, options);
    if (!prepared.valid()) return {};

    try
    {
        cancel_media_2d_upload(prepared);
        if (const auto pending = pendingMedia.find(key); pending != pendingMedia.end())
            gpu.wait(pending->second.fence);
        reap_cancelled_uploads();
        Media asset;
        asset.handle = prepared_media_handle(prepared);
        asset.handle.id = nextMedia++;
        const auto& settings = prepared.options();
        for (uint32_t first = 0u; first < prepared.frame_count();)
        {
            gpu.begin(true);
            const uint32_t end = first + std::min(8u, prepared.frame_count() - first);
            for (; first < end; ++first)
            {
                const auto frame = prepared_media_frame(prepared, first);
                asset.frames.push_back(gpu.upload_texture(frame.width, frame.height, frame.rgba,
                    settings.srgb, settings.generateMipmaps));
            }
            gpu.submit();
        }
        asset.handle.drawable = !asset.frames.empty();
        const auto id = asset.handle.id;
        media.emplace(id, std::move(asset));
        try { mediaCache.emplace(key, id); } catch (...) { media.erase(id); throw; }
        scene.mark_dirty();
        return media.at(id).handle;
    }
    catch (const std::exception& error)
    {
        gpu.abandon();
        Logger::fetch_logger()->warning(std::string("DirectX 12 media upload: ") + error.what());
        return {};
    }
}

Media2DUploadResult Renderer::upload_media_2d(const PreparedMedia2D& prepared, uint32_t maxFrameUploads)
{
    if (!ready() || !prepared.valid()) return { {}, true };
    if (!maxFrameUploads) return {};
    reap_cancelled_uploads();
    const auto& key = prepared.cache_key();
    if (const auto found = mediaCache.find(key); found != mediaCache.end())
        return { media.at(found->second).handle, true };
    auto pending = pendingMedia.find(key);
    if (pending == pendingMedia.end())
    {
        const size_t size = prepared.decoded_byte_count();
        if (size > mediaUploadLimit) return { {}, true };
        if (pendingMedia.size() >= maxPendingMedia || size > mediaUploadLimit - reservedMediaBytes) return {};
        auto handle = prepared_media_handle(prepared);
        handle.id = nextMedia++;
        pending = pendingMedia.try_emplace(key, Media { std::move(handle), {}, 0u, size }).first;
        reservedMediaBytes += size;
    }
    auto& asset = pending->second;
    if (asset.cancelled || !gpu.complete(asset.fence)) return {};
    if (asset.frames.size() < prepared.frame_count())
    {
        if (!gpu.begin(false)) return {};
        try
        {
            const auto& options = prepared.options();
            uint32_t index = static_cast<uint32_t>(asset.frames.size());
            const uint32_t end = index + std::min(maxFrameUploads, prepared.frame_count() - index);
            for (; index < end; ++index)
            {
                const auto frame = prepared_media_frame(prepared, index);
                asset.frames.push_back(gpu.upload_texture(frame.width, frame.height, frame.rgba, options.srgb, options.generateMipmaps));
            }
            asset.fence = gpu.submit();
        }
        catch (...)
        {
            gpu.abandon();
            throw;
        }
        return {};
    }

    asset.handle.drawable = !asset.frames.empty();
    const uint32_t id = asset.handle.id;
    const auto reservation = asset.reserved;
    media.emplace(id, std::move(asset));
    try { mediaCache.emplace(key, id); }
    catch (...) { media.erase(id); throw; }
    pendingMedia.erase(pending);
    reservedMediaBytes -= reservation;
    scene.mark_dirty();
    return { media.at(id).handle, true };
}

void Renderer::cancel_media_2d_upload(const PreparedMedia2D& prepared)
{
    if (const auto found = pendingMedia.find(prepared.cache_key()); found != pendingMedia.end())
    {
        found->second.cancelled = true;
        bool complete = false;
        try { complete = gpu.complete(found->second.fence); }
        catch (const std::exception& error) { presentation_failed(error); }
        if (complete)
        {
            reservedMediaBytes -= found->second.reserved;
            pendingMedia.erase(found);
        }
    }
}

void Renderer::reap_cancelled_uploads()
{
    std::erase_if(pendingMedia, [&](const auto& entry) {
        const auto& asset = entry.second;
        if (!asset.cancelled || !gpu.complete(asset.fence)) return false;
        reservedMediaBytes -= asset.reserved;
        return true;
    });
}

bool Renderer::load_renderer2d_font(const std::filesystem::path& path, const Renderer2DFontAtlasLoadOptions& options)
{
    return load_font(path, options, true);
}

bool Renderer::load_font(const std::filesystem::path& path, const Renderer2DFontAtlasLoadOptions& options, bool explicitRequest)
{
    if (!ready()) return false;
    try
    {
        Renderer2DFontAtlas replacement;
        replacement.set_pixel_scale(font.opticalPixelScale);
        Texture texture;
        const bool loaded = replacement.load_with_upload(path, options,
            [&](uint32_t width, uint32_t height, const auto& rgba) {
                if (fontTexture.resource) gpu.drain();
                gpu.begin(true);
                texture = gpu.upload_texture(width, height, rgba, false, false, true);
                gpu.submit();
                return true;
            });
        if (!loaded) return false;
        font = std::move(replacement);
        fontTexture = std::move(texture);
        fontPath = path;
        fontOptions = options;
        if (explicitRequest)
        {
            attemptedGlyphs.clear();
            checkedText.clear();
        }
        refresh_localised_texts();
        scene.registry().view<TextComponent>(entt::exclude<LocalisedTextComponent>).each([&](entt::entity entity, TextComponent&) {
            apply_font_layout(font, scene.registry(), entity);
        });
        scene.mark_dirty();
        return true;
    }
    catch (const std::exception& error)
    {
        gpu.abandon();
        Logger::fetch_logger()->warning(std::string("DirectX 12 font upload: ") + error.what());
        return false;
    }
}

void Renderer::ensure_glyphs()
{
    if (fontPath.empty() || !font.loaded() || scannedGeneration == scene.frame_generation()) return;
    scannedGeneration = scene.frame_generation();
    std::erase_if(checkedText, [&](const auto& entry) {
        return !scene.registry().valid(entry.first) || !scene.registry().all_of<TextComponent>(entry.first);
    });
    Renderer2DFontAtlasLoadOptions expanded = fontOptions;
    bool needsNewGlyphs = false;
    scene.registry().view<const TextComponent>().each([&](entt::entity entity, const TextComponent& text) {
        const auto found = checkedText.find(entity);
        if (found != checkedText.end() && found->second == text.text) return;
        checkedText.insert_or_assign(entity, text.text);
        bool missing = false;
        for (const uint32_t codepoint : font.missing_codepoints(text.text))
            missing = attemptedGlyphs.insert(codepoint).second || missing;
        if (!missing) return;
        if (!expanded.preloadText.empty()) expanded.preloadText.push_back('\n');
        expanded.preloadText += text.text;
        needsNewGlyphs = true;
    });
    if (!needsNewGlyphs) return;
    expanded.requireRequestedGlyphs = false;
    load_font(fontPath, expanded, false);
    scannedGeneration = scene.frame_generation();
}

bool Renderer::load_localisation_directory(const std::filesystem::path& path)
{
    if (!localiser.load_directory(path)) return false;
    refresh_localised_texts();
    return true;
}

bool Renderer::load_localisation_directories(const std::vector<std::filesystem::path>& paths)
{
    localiser.clear();
    bool loaded = false;
    for (const auto& path : paths) loaded = localiser.load_directory(path, loaded) || loaded;
    if (loaded) refresh_localised_texts();
    return loaded;
}

bool Renderer::set_locale(const std::string& localeValue)
{
    if (!localiser.set_locale(localeValue)) return false;
    scene.registry().ctx().insert_or_assign(UiLayoutDirectionComponent { ui_locale_layout_direction(localiser.locale()) });
    refresh_localised_texts();
    scene.mark_dirty();
    return true;
}

void Renderer::refresh_localised_texts()
{
    bool refreshed = false;
    scene.registry().view<TextComponent, const LocalisedTextComponent>().each(
        [&](entt::entity entity, TextComponent& text, const LocalisedTextComponent& localised) {
            text.text = localiser.resolve(localised.value);
            apply_font_layout(font, scene.registry(), entity);
            refreshed = true;
        });
    if (refreshed) scene.mark_dirty();
}

bool Renderer::set_external_backdrop_rgba(uint32_t width, uint32_t height, const unsigned char* rgba, std::size_t count)
{
    if (!ready()) return false;
    if (!width || !height || !rgba)
    {
        clear_external_backdrop();
        return false;
    }
    if (width != extent.width || height != extent.height || count != static_cast<size_t>(width) * height * 4u) return false;
    try
    {
        gpu.drain();
        gpu.begin(true);
        auto uploaded = gpu.upload_texture(width, height, std::span(rgba, count), false, false, true);
        gpu.submit();
        externalBackdrop = std::move(uploaded);
        scene.mark_dirty();
        return true;
    }
    catch (const std::exception& error)
    {
        gpu.abandon();
        Logger::fetch_logger()->warning(std::string("DirectX 12 backdrop upload: ") + error.what());
        return false;
    }
}

void Renderer::clear_external_backdrop()
{
    if (!externalBackdrop.resource) return;
    try
    {
        gpu.drain();
        externalBackdrop = {};
        scene.mark_dirty();
    }
    catch (const std::exception& error)
    {
        presentation_failed(error);
    }
}
}
