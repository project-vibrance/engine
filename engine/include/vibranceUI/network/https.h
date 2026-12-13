// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once
#include <chrono>
#include <cstdint>
#include <functional>
#include <span>
#include <string>
#include <string_view>

namespace vibrance
{
struct HttpsOptions
{
    std::uint64_t maximumBytes;
    std::chrono::seconds connectionTimeout { 5 };
    std::chrono::seconds inactivityTimeout { 5 };
    std::chrono::seconds deadline { 90 };
    unsigned redirectLimit = 0;
    std::string_view userAgent = "Vibrance";
    std::string_view bearerToken;
    std::string_view accept;
    bool bypassCache = false;
    bool automaticProxy = false;
};

struct HttpsResult
{
    std::uint64_t received = 0;
    std::uint64_t total = 0;
    unsigned status = 0;
    std::string error;
    explicit operator bool() const { return error.empty(); }
};

using HttpsSink = std::function<bool(std::span<const unsigned char>)>;
using HttpsCancelled = std::function<bool()>;
using HttpsProgress = std::function<void(std::uint64_t received, std::uint64_t total)>;

HttpsResult fetch_https(std::string_view url, const HttpsOptions& options, const HttpsSink& sink,
    const HttpsCancelled& cancelled = {}, const HttpsProgress& progress = {});
}
