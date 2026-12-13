// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/renderer/common/deferred_media_loader.h>
#include <vibranceUI/renderer/renderer.h>
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <mutex>
#include <thread>
#include <stdexcept>
#include <vector>

namespace
{
using namespace std::chrono_literals;

void require(bool condition, const char* message)
{
    if (!condition) throw std::runtime_error(message);
}

struct ControlledDecoder
{
    std::mutex mutex;
    std::condition_variable_any changed;
    std::vector<std::filesystem::path> started;
    std::vector<std::stop_token> cancellations;
    std::atomic<unsigned> completed = 0;
    bool releaseFirst = false;
    bool ignoreFirstCancellation = false;

    PreparedMedia2D prepare(const std::filesystem::path& path,
        const Media2DLoadOptions& options, std::stop_token stop)
    {
        std::unique_lock lock(mutex);
        started.push_back(path);
        cancellations.push_back(stop);
        const auto index = started.size() - 1;
        require(options.maxDecodedBytes == 1234, "The decoder did not receive its request options.");
        changed.notify_all();
        if (index == 0 && ignoreFirstCancellation)
            changed.wait(lock, [&] { return releaseFirst; });
        else
            changed.wait(lock, stop, [&] { return index == 0 && releaseFirst; });
        ++completed;
        changed.notify_all();
        return {};
    }

    void wait_for_requests(std::size_t count)
    {
        std::unique_lock lock(mutex);
        require(changed.wait_for(lock, 5s, [&] { return started.size() >= count; }),
            "The background decoder did not start the expected request.");
    }

    void release_first()
    {
        std::lock_guard lock(mutex);
        releaseFirst = true;
        changed.notify_all();
    }

    std::size_t request_count()
    {
        std::lock_guard lock(mutex);
        return started.size();
    }
};

DeferredMediaLoader::Prepare callback(ControlledDecoder& decoder)
{
    return [&decoder](const auto& path, const auto& options, auto stop) {
        return decoder.prepare(path, options, stop);
    };
}
}

int main()
{
    Media2DLoadOptions options;
    options.maxDecodedBytes = 1234;

    // Construction is dormant; a blocked decoder does not prevent the owner
    // from continuing to draw, queue another view, or cancel a hidden image.
    {
        ControlledDecoder decoder;
        DeferredMediaLoader loader(callback(decoder));
        require(!loader.busy() && decoder.request_count() == 0, "An unused loader started decoding.");
        require(loader.request({}, options).finished && !loader.busy(),
            "An empty image path created background work.");
        const auto result = loader.request("account-avatar.gif", options);
        require(!result.finished && loader.busy() && loader.active_path() == "account-avatar.gif",
            "A queued image did not retain its placeholder.");
        decoder.wait_for_requests(1);
        require(decoder.completed == 0, "The injected decoder did not remain blocked.");
        require(!loader.request("other-banner.gif", options).finished &&
            loader.active_path() == "account-avatar.gif" && decoder.request_count() == 1,
            "A second visible image created concurrent decoders or replaced the active job.");
        loader.cancel(nullptr);
        require(!loader.busy() && loader.active_path().empty(),
            "Navigation waited for decoding instead of cancelling the pending image.");
        require(decoder.cancellations.front().stop_requested(),
            "Navigation did not signal cancellation to the active decoder.");
    }

    // A decoder can finish its current library call after cancellation. The
    // replacement job must keep its own generation, path and fresh stop token.
    {
        ControlledDecoder decoder;
        decoder.ignoreFirstCancellation = true;
        DeferredMediaLoader loader(callback(decoder));
        loader.request("old-account.gif", options);
        decoder.wait_for_requests(1);
        loader.cancel(nullptr);
        loader.request("new-account.gif", options);
        require(loader.busy() && loader.active_path() == "new-account.gif",
            "A replacement image could not queue whilst the old decoder unwound.");
        require(decoder.request_count() == 1, "Cancellation created a second decoding thread.");
        decoder.release_first();
        decoder.wait_for_requests(2);
        {
            std::lock_guard lock(decoder.mutex);
            require(decoder.started[1] == "new-account.gif" &&
                !decoder.cancellations[1].stop_requested(),
                "A stale request cancelled or replaced the current generation.");
        }
        require(loader.busy() && loader.active_path() == "new-account.gif",
            "The stale result changed the replacement image's state.");
        loader.clear(nullptr);
        require(!loader.busy() && loader.active_path().empty(),
            "Closing the engine left a pending image attached to it.");
    }

    // Destruction wakes and joins the owned decoder; no callback can outlive
    // the Settings state or attempt to upload into a destroyed Engine.
    {
        ControlledDecoder decoder;
        {
            DeferredMediaLoader loader(callback(decoder));
            loader.request("closing-settings.gif", options);
            decoder.wait_for_requests(1);
        }
        require(decoder.completed == 1 && decoder.cancellations.front().stop_requested(),
            "Loader destruction left an uncancelled decoder running.");
    }
}
