// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/core/path_utf8.h>
#include <vibranceUI/renderer/common/deferred_media_loader.h>
#include <vibranceUI/renderer/renderer.h>
#include <algorithm>
#include <condition_variable>
#include <iomanip>
#include <locale>
#include <mutex>
#include <optional>
#include <sstream>
#include <thread>
#include <unordered_map>
#include <utility>

struct DeferredMediaLoader::Impl
{
    Impl(Prepare prepare, DeferredMediaLoaderOptions options)
        : options_(options), prepare_(std::move(prepare)) {}

    ~Impl()
    {
        cancellation_.request_stop();
        worker_.request_stop();
        wake_.notify_all();
    }

    Media2DUploadResult request(const std::filesystem::path& path, const Media2DLoadOptions& options)
    {
        if (path.empty()) return { {}, true };
        const auto key = request_key(path, options);
        if (const auto found = completed_.find(key); found != completed_.end()) return found->second;
        if (!activeKey_.empty()) return {};
        activeKey_ = key;
        activePath_ = path;
        cancellation_ = std::stop_source {};
        {
            const std::lock_guard lock(mutex_);
            job_ = Job { ++generation_, path, options, cancellation_.get_token() };
            ready_.reset();
        }
        try
        {
            if (!worker_.joinable()) worker_ = std::jthread([this](std::stop_token stop) { run(stop); });
        }
        catch (...)
        {
            const std::lock_guard lock(mutex_);
            job_.reset();
            complete({ {}, true });
            return { {}, true };
        }
        wake_.notify_one();
        return {};
    }

    void pump(Engine& engine)
    {
        if (activeKey_.empty()) return;
        {
            const std::lock_guard lock(mutex_);
            if (ready_ && ready_->generation == generation_)
            {
                prepared_ = std::move(ready_->media);
                ready_.reset();
                if (!prepared_.valid())
                {
                    complete({ {}, true });
                    return;
                }
                if (!fits_resident_budget(prepared_))
                {
                    complete({ {}, true });
                    return;
                }
            }
        }
        if (!prepared_.valid()) return;
        const auto uploaded = engine.upload_media_2d(prepared_, std::max(1u, options_.uploadFramesPerPump));
        if (uploaded.finished) complete(uploaded);
    }

    void cancel(Engine* engine)
    {
        cancellation_.request_stop();
        if (engine && prepared_.valid()) engine->cancel_media_2d_upload(prepared_);
        prepared_ = {};
        activeKey_.clear();
        activePath_.clear();
        const std::lock_guard lock(mutex_);
        ++generation_;
        job_.reset();
        ready_.reset();
    }

    void clear(Engine* engine)
    {
        cancel(engine);
        completed_.clear();
    }
    bool busy() const { return !activeKey_.empty(); }
    const std::filesystem::path& active_path() const { return activePath_; }

private:
    struct Job
    {
        std::uint64_t generation;
        std::filesystem::path path;
        Media2DLoadOptions options;
        std::stop_token stop;
    };
    struct Ready { std::uint64_t generation; PreparedMedia2D media; };

    static std::string request_key(const std::filesystem::path& path, const Media2DLoadOptions& o)
    {
        std::ostringstream key;
        key.imbue(std::locale::classic());
        key << vibrance::path_utf8(path.lexically_normal()) << '|' << o.rasterWidth << '|' << o.rasterHeight << '|'
            << o.srgb << o.generateMipmaps << o.premultiplyAlpha << o.trimTransparentBorders << '|'
            << o.maxAnimationFrames << '|' << o.svgAnimationFrames << '|'
            << std::setprecision(17) << o.svgAnimationFrameRate << '|' << o.lottieAnimationFrames << '|'
            << o.maxVideoFrames << '|' << o.maxVideoPixels << '|' << o.maxDecodedBytes << '|' << o.resizeRasterImages;
        return key.str();
    }
    bool fits_resident_budget(const PreparedMedia2D& prepared) const
    {
        const auto limit = options_.maximumResidentBytes;
        const auto bytes = prepared.decoded_byte_count();
        if (bytes > limit / 2u) return false;
        std::size_t remaining = limit - bytes * 2u;
        for (const auto& [key, result] : completed_)
        {
            const auto& image = result.handle;
            if (!image.valid()) continue;
            const auto width = std::max<std::size_t>(image.pixelSize.x, 1u);
            const auto height = std::max<std::size_t>(image.pixelSize.y, 1u);
            const auto frames = std::max<std::size_t>(image.frameCount, 1u);
            if (width > remaining / 4u / height / frames) return false;
            const auto resident = width * height * frames * 4u;
            if (resident > remaining / 2u) return false;
            remaining -= resident * 2u;
        }
        return true;
    }
    void complete(Media2DUploadResult result)
    {
        completed_[activeKey_] = std::move(result);
        prepared_ = {};
        activeKey_.clear();
        activePath_.clear();
    }
    void run(std::stop_token stop)
    {
        while (!stop.stop_requested())
        {
            std::optional<Job> next;
            {
                std::unique_lock lock(mutex_);
                if (!wake_.wait(lock, stop, [this] { return job_.has_value(); })) break;
                next = std::move(job_);
                job_.reset();
            }
            PreparedMedia2D decoded;
            try { decoded = prepare_(next->path, next->options, next->stop); }
            catch (...) {}
            if (stop.stop_requested()) break;
            const std::lock_guard lock(mutex_);
            if (!next->stop.stop_requested() && next->generation == generation_)
                ready_ = Ready { next->generation, std::move(decoded) };
        }
    }

    DeferredMediaLoaderOptions options_;
    Prepare prepare_;
    std::mutex mutex_;
    std::condition_variable_any wake_;
    std::optional<Job> job_;
    std::optional<Ready> ready_;
    std::uint64_t generation_ = 0;
    std::stop_source cancellation_;
    std::string activeKey_;
    std::filesystem::path activePath_;
    PreparedMedia2D prepared_;
    std::unordered_map<std::string, Media2DUploadResult> completed_;
    std::jthread worker_;
};

DeferredMediaLoader::DeferredMediaLoader(DeferredMediaLoaderOptions options)
    : DeferredMediaLoader(prepare_media_2d, options) {}

DeferredMediaLoader::DeferredMediaLoader(Prepare prepare, DeferredMediaLoaderOptions options)
    : impl_(std::make_unique<Impl>(std::move(prepare), options)) {}

DeferredMediaLoader::~DeferredMediaLoader() = default;

Media2DUploadResult DeferredMediaLoader::request(const std::filesystem::path& path, const Media2DLoadOptions& options)
{
    return impl_->request(path, options);
}

void DeferredMediaLoader::pump(Engine& engine)
{
    impl_->pump(engine);
}

void DeferredMediaLoader::cancel(Engine* engine)
{
    impl_->cancel(engine);
}

void DeferredMediaLoader::clear(Engine* engine)
{
    impl_->clear(engine);
}

bool DeferredMediaLoader::busy() const
{
    return impl_->busy();
}

const std::filesystem::path& DeferredMediaLoader::active_path() const
{
    return impl_->active_path();
}
