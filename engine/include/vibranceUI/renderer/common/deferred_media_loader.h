// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <vibranceUI/renderer/common/media2d.h>

class Engine;

struct DeferredMediaLoaderOptions
{
    std::size_t maximumResidentBytes = 256u * 1024u * 1024u;
    unsigned uploadFramesPerPump = 1;
};

class VIBRANCE_ENGINE_API DeferredMediaLoader
{
public:
    using Prepare = std::function<PreparedMedia2D(const std::filesystem::path&,
        const Media2DLoadOptions&, std::stop_token)>;

    explicit DeferredMediaLoader(DeferredMediaLoaderOptions options = {});
    explicit DeferredMediaLoader(Prepare prepare, DeferredMediaLoaderOptions options = {});
    ~DeferredMediaLoader();
    DeferredMediaLoader(const DeferredMediaLoader&) = delete;
    DeferredMediaLoader& operator=(const DeferredMediaLoader&) = delete;

    Media2DUploadResult request(const std::filesystem::path& path, const Media2DLoadOptions& options = {});
    void pump(Engine& engine);
    void cancel(Engine* engine);
    void clear(Engine* engine);
    bool busy() const;
    const std::filesystem::path& active_path() const;

private:
    struct Impl;
    std::unique_ptr<Impl> impl_;
};
