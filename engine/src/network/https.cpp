// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/network/https.h>
#include <algorithm>
#include <array>
#include <climits>
#include <cwchar>
#include <limits>
#include <memory>
#include <utility>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <winhttp.h>
#else
#include <curl/curl.h>
#endif

namespace vibrance
{
namespace
{
struct Transfer
{
    const HttpsOptions& options;
    const HttpsSink& sink;
    const HttpsCancelled& cancelled;
    const HttpsProgress& progress;
    HttpsResult result {};

    bool failed(std::string error)
    {
        result.error = std::move(error);
        return false;
    }

    bool active()
    {
        if (!result.error.empty()) return false;
        if (cancelled && cancelled()) return failed("Download cancelled.");
        return true;
    }

    bool expect(std::uint64_t total)
    {
        result.total = total;
        return total <= options.maximumBytes || failed("The download exceeds its size limit.");
    }

    bool write(std::span<const unsigned char> bytes)
    {
        if (!active()) return false;
        if (bytes.size() > options.maximumBytes - result.received)
            return failed("The download exceeds its size limit.");
        if (!sink(bytes)) return failed("Could not save the download.");
        result.received += bytes.size();
        if (progress) progress(result.received, result.total);
        return true;
    }

    bool success_status()
    {
        return result.status == 200 || failed("The server returned HTTP " + std::to_string(result.status) + ".");
    }
};

template<typename Character>
struct RequestHeaders
{
    std::basic_string<Character> value;

    ~RequestHeaders()
    {
        volatile Character* bytes = value.data();
        for (std::size_t index = 0; index < value.size(); ++index) bytes[index] = {};
    }
};

#if defined(_WIN32)
std::wstring wide(std::string_view text)
{
    if (text.empty() || text.size() > static_cast<std::size_t>(std::numeric_limits<int>::max())) return {};
    const auto size = static_cast<int>(text.size());
    const auto length = MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, nullptr, 0);
    if (length <= 0) return {};
    std::wstring result(static_cast<std::size_t>(length), L'\0');
    MultiByteToWideChar(CP_UTF8, MB_ERR_INVALID_CHARS, text.data(), size, result.data(), length);
    return result;
}

void download(std::string_view url, Transfer& transfer)
{
    const auto& options = transfer.options;
    const auto address = wide(url);
    URL_COMPONENTS parts {};
    parts.dwStructSize = sizeof(parts);
    parts.dwHostNameLength = parts.dwUrlPathLength = parts.dwExtraInfoLength = DWORD(-1);
    if (address.empty() || !WinHttpCrackUrl(address.c_str(), 0, 0, &parts) ||
        parts.nScheme != INTERNET_SCHEME_HTTPS || !parts.dwHostNameLength)
    {
        transfer.failed("Enter a valid HTTPS URL.");
        return;
    }
    const auto deadline = std::chrono::steady_clock::now() + options.deadline;
    const auto active = [&] {
        return transfer.active() && (std::chrono::steady_clock::now() < deadline ||
            transfer.failed("The download timed out."));
    };
    const auto timeout = [](std::chrono::seconds seconds) {
        return static_cast<int>(std::min<std::chrono::seconds::rep>(seconds.count(), INT_MAX / 1000) * 1000);
    };
    const std::wstring host(parts.lpszHostName, parts.dwHostNameLength);
    std::wstring target = parts.dwUrlPathLength ? std::wstring(parts.lpszUrlPath, parts.dwUrlPathLength) : L"/";
    if (parts.dwExtraInfoLength) target.append(parts.lpszExtraInfo, parts.dwExtraInfoLength);
    const auto agent = wide(options.userAgent);
    using Http = std::unique_ptr<void, decltype(&WinHttpCloseHandle)>;
    Http session(WinHttpOpen(agent.c_str(), options.automaticProxy ? WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY :
        WINHTTP_ACCESS_TYPE_DEFAULT_PROXY, WINHTTP_NO_PROXY_NAME, WINHTTP_NO_PROXY_BYPASS, 0), WinHttpCloseHandle);
    const int connectTimeout = timeout(std::min(options.connectionTimeout, options.deadline));
    const int readTimeout = timeout(std::min(options.inactivityTimeout, options.deadline));
    if (!session || !WinHttpSetTimeouts(session.get(), connectTimeout, connectTimeout, readTimeout, readTimeout))
    {
        transfer.failed("Could not initialise the HTTPS connection.");
        return;
    }
    Http connection(WinHttpConnect(session.get(), host.c_str(), parts.nPort, 0), WinHttpCloseHandle);
    Http request(connection ? WinHttpOpenRequest(connection.get(), L"GET", target.c_str(),
        nullptr, WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES, WINHTTP_FLAG_SECURE) : nullptr, WinHttpCloseHandle);
    DWORD redirect = options.redirectLimit && options.bearerToken.empty() ?
        WINHTTP_OPTION_REDIRECT_POLICY_DISALLOW_HTTPS_TO_HTTP : WINHTTP_OPTION_REDIRECT_POLICY_NEVER;
    DWORD limit = options.redirectLimit;
    DWORD features = WINHTTP_DISABLE_AUTHENTICATION | WINHTTP_DISABLE_COOKIES;
    if (!request || !WinHttpSetOption(request.get(), WINHTTP_OPTION_REDIRECT_POLICY, &redirect, sizeof(redirect)) ||
        !WinHttpSetOption(request.get(), WINHTTP_OPTION_DISABLE_FEATURE, &features, sizeof(features)) ||
        (redirect != WINHTTP_OPTION_REDIRECT_POLICY_NEVER &&
            !WinHttpSetOption(request.get(), WINHTTP_OPTION_MAX_HTTP_AUTOMATIC_REDIRECTS, &limit, sizeof(limit))))
    {
        transfer.failed("Could not configure the HTTPS request.");
        return;
    }
    RequestHeaders<wchar_t> headers;
    if (!options.accept.empty()) headers.value += L"Accept: " + wide(options.accept) + L"\r\n";
    if (options.bypassCache) headers.value += L"Cache-Control: no-cache\r\n";
    if (!options.bearerToken.empty())
    {
        RequestHeaders<wchar_t> bearer { wide(options.bearerToken) };
        if (bearer.value.empty())
        {
            transfer.failed("Invalid HTTPS authorisation token.");
            return;
        }
        headers.value += L"Authorization: Bearer ";
        headers.value += bearer.value;
        headers.value += L"\r\n";
    }
    if (!active()) return;
    if (!WinHttpSendRequest(request.get(), headers.value.empty() ? nullptr : headers.value.c_str(),
            static_cast<DWORD>(headers.value.size()), WINHTTP_NO_REQUEST_DATA, 0, 0, 0) ||
        !WinHttpReceiveResponse(request.get(), nullptr))
    {
        if (active()) transfer.failed("The HTTPS request failed (" + std::to_string(GetLastError()) + ").");
        return;
    }
    if (!active()) return;
    DWORD status = 0;
    DWORD length = sizeof(status);
    WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
        WINHTTP_HEADER_NAME_BY_INDEX, &status, &length, WINHTTP_NO_HEADER_INDEX);
    transfer.result.status = status;
    if (!transfer.success_status()) return;

    wchar_t contentLength[32] {};
    length = sizeof(contentLength);
    if (WinHttpQueryHeaders(request.get(), WINHTTP_QUERY_CONTENT_LENGTH, WINHTTP_HEADER_NAME_BY_INDEX,
            contentLength, &length, WINHTTP_NO_HEADER_INDEX))
    {
        wchar_t* end = nullptr;
        const auto expected = std::wcstoull(contentLength, &end, 10);
        if (end != contentLength && !*end && !transfer.expect(expected)) return;
    }
    std::array<unsigned char, 64 * 1024> buffer;
    while (active())
    {
        DWORD count = 0;
        if (!WinHttpReadData(request.get(), buffer.data(), static_cast<DWORD>(buffer.size()), &count))
        {
            if (active()) transfer.failed("The download was interrupted.");
            return;
        }
        if (!active() || count == 0 || !transfer.write({ buffer.data(), count })) return;
    }
}
#else
void download(std::string_view url, Transfer& transfer)
{
    const auto& options = transfer.options;
    static const auto initialised = curl_global_init(CURL_GLOBAL_DEFAULT);
    using Curl = std::unique_ptr<CURL, decltype(&curl_easy_cleanup)>;
    Curl handle(initialised == CURLE_OK ? curl_easy_init() : nullptr, curl_easy_cleanup);
    if (!handle)
    {
        transfer.failed("Could not initialise the HTTPS connection.");
        return;
    }
    struct Context { Transfer& transfer; CURL* handle; } context { transfer, handle.get() };
    const std::string address(url);
    const std::string agent(options.userAgent);
    using CurlHeaders = std::unique_ptr<curl_slist, decltype(&curl_slist_free_all)>;
    CurlHeaders headers(nullptr, curl_slist_free_all);
    const auto addHeader = [&](const char* value) {
        const auto list = curl_slist_append(headers.get(), value);
        if (!list) return transfer.failed("Could not prepare the HTTPS request.");
        headers.release();
        headers.reset(list);
        return true;
    };
    if (!options.accept.empty() && !addHeader(("Accept: " + std::string(options.accept)).c_str())) return;
    if (options.bypassCache && !addHeader("Cache-Control: no-cache")) return;
    if (!options.bearerToken.empty())
    {
        RequestHeaders<char> bearer { "Authorization: Bearer " };
        bearer.value += options.bearerToken;
        if (!addHeader(bearer.value.c_str())) return;
    }
    const auto seconds = [](std::chrono::seconds value) {
        return static_cast<long>(std::min<std::chrono::seconds::rep>(value.count(), LONG_MAX));
    };
    curl_easy_setopt(handle.get(), CURLOPT_URL, address.c_str());
    curl_easy_setopt(handle.get(), CURLOPT_HTTPHEADER, headers.get());
    curl_easy_setopt(handle.get(), CURLOPT_USERAGENT, agent.c_str());
#if LIBCURL_VERSION_NUM >= 0x075500
    curl_easy_setopt(handle.get(), CURLOPT_PROTOCOLS_STR, "https");
    curl_easy_setopt(handle.get(), CURLOPT_REDIR_PROTOCOLS_STR, "https");
#else
    curl_easy_setopt(handle.get(), CURLOPT_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
    curl_easy_setopt(handle.get(), CURLOPT_REDIR_PROTOCOLS, static_cast<long>(CURLPROTO_HTTPS));
#endif
    curl_easy_setopt(handle.get(), CURLOPT_FOLLOWLOCATION, options.redirectLimit && options.bearerToken.empty() ? 1L : 0L);
    curl_easy_setopt(handle.get(), CURLOPT_MAXREDIRS, static_cast<long>(std::min(options.redirectLimit, 100u)));
    curl_easy_setopt(handle.get(), CURLOPT_SSL_VERIFYPEER, 1L);
    curl_easy_setopt(handle.get(), CURLOPT_SSL_VERIFYHOST, 2L);
    curl_easy_setopt(handle.get(), CURLOPT_NOSIGNAL, 1L);
    curl_easy_setopt(handle.get(), CURLOPT_CONNECTTIMEOUT, seconds(options.connectionTimeout));
    curl_easy_setopt(handle.get(), CURLOPT_LOW_SPEED_LIMIT, 1L);
    curl_easy_setopt(handle.get(), CURLOPT_LOW_SPEED_TIME, seconds(options.inactivityTimeout));
    curl_easy_setopt(handle.get(), CURLOPT_TIMEOUT, seconds(options.deadline));
    curl_easy_setopt(handle.get(), CURLOPT_NOPROGRESS, 0L);
    curl_easy_setopt(handle.get(), CURLOPT_XFERINFODATA, &context);
    curl_easy_setopt(handle.get(), CURLOPT_XFERINFOFUNCTION,
        +[](void* raw, curl_off_t size, curl_off_t, curl_off_t, curl_off_t) -> int {
            auto& ctx = *static_cast<Context*>(raw);
            try
            {
                if (!ctx.transfer.active()) return 1;
                long status = 0;
                curl_easy_getinfo(ctx.handle, CURLINFO_RESPONSE_CODE, &status);
                return status == 200 && size > 0 && !ctx.transfer.expect(static_cast<std::uint64_t>(size));
            }
            catch (...) { return 1; }
        });
    curl_easy_setopt(handle.get(), CURLOPT_WRITEDATA, &context);
    curl_easy_setopt(handle.get(), CURLOPT_WRITEFUNCTION,
        +[](char* data, std::size_t size, std::size_t count, void* raw) -> std::size_t {
            auto& ctx = *static_cast<Context*>(raw);
            if (size && count > std::numeric_limits<std::size_t>::max() / size) return 0;
            const auto bytes = size * count;
            long status = 0;
            curl_easy_getinfo(ctx.handle, CURLINFO_RESPONSE_CODE, &status);
            if (status != 200) return bytes;
            try
            {
                return ctx.transfer.write({ reinterpret_cast<const unsigned char*>(data), bytes }) ? bytes : 0;
            }
            catch (...) { return 0; }
        });
    const auto result = curl_easy_perform(handle.get());
    long status = 0;
    curl_easy_getinfo(handle.get(), CURLINFO_RESPONSE_CODE, &status);
    transfer.result.status = static_cast<unsigned>(status);
    if (!transfer.active()) return;
    if (result != CURLE_OK) transfer.failed(std::string("The HTTPS request failed. ") + curl_easy_strerror(result));
    else transfer.success_status();
}
#endif
}

HttpsResult fetch_https(std::string_view url, const HttpsOptions& options, const HttpsSink& sink,
    const HttpsCancelled& cancelled, const HttpsProgress& progress)
{
    Transfer transfer { options, sink, cancelled, progress };
    const auto validHeader = [](std::string_view value) {
        return value.find_first_of(std::string_view("\r\n\0", 3)) == value.npos;
    };
    constexpr std::string_view scheme = "https://";
    const bool https = std::ranges::equal(url.substr(0, scheme.size()), scheme, [](char input, char expected) {
        return input == expected || (input >= 'A' && input <= 'Z' && input + ('a' - 'A') == expected);
    });
    if (!https || !sink || !validHeader(url) || !validHeader(options.accept) || !validHeader(options.userAgent) ||
        !validHeader(options.bearerToken) || options.connectionTimeout.count() <= 0 ||
        options.inactivityTimeout.count() <= 0 || options.deadline.count() <= 0)
        transfer.failed("Invalid HTTPS request options.");
    try
    {
        if (transfer.active()) download(url, transfer);
    }
    catch (...) { transfer.failed("Could not complete the HTTPS download."); }
    return std::move(transfer.result);
}
}
