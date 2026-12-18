// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/export.h>

#include <cstddef>
#include <cstdint>
#include <functional>
#include <memory>
#include <span>
#include <string_view>

class AudioSpectrumProcessor;

enum class AudioLoopbackCaptureMode : std::uint8_t
{
    eSystemOutput,
    eProcessTree
};

struct AudioLoopbackCaptureOptions
{
    AudioLoopbackCaptureMode mode = AudioLoopbackCaptureMode::eSystemOutput;
    std::uint32_t targetProcessId = 0u;
};

struct AudioLoopbackCaptureCallbacks
{


    std::function<void(std::span<const float>, float sampleRateHz)> onSamples;
    std::function<void()> onReset;

    std::function<void(float)> onSourceVolume;
};

struct AudioLoopbackFormat
{
    std::uint32_t sampleRateHz = 0u;
    std::uint16_t channels = 0u;
    std::uint16_t bitsPerSample = 0u;
    std::uint16_t bytesPerFrame = 0u;
    bool floatingPoint = false;

    bool operator==(const AudioLoopbackFormat&) const = default;
};

struct AudioLoopbackCaptureStatus
{
    AudioLoopbackFormat format;
    std::uint64_t framesCaptured = 0u;
    std::uint64_t discontinuities = 0u;
};

using AudioLoopbackPacketCallback = std::function<void(std::span<const std::byte>,
    const AudioLoopbackFormat&, std::uint32_t frameCount, bool discontinuity)>;

enum class AudioLoopbackVerification : std::uint8_t
{
    eUnavailable,
    eInconclusive,
    eChanged,
    eBitPerfect
};

VIBRANCE_ENGINE_API AudioLoopbackVerification verify_audio_loopback_capture(AudioLoopbackCaptureMode mode);



class VIBRANCE_ENGINE_API AudioLoopbackCapture
{
public:

    explicit AudioLoopbackCapture(
        AudioSpectrumProcessor& processor,
        AudioLoopbackCaptureOptions options = {});
    explicit AudioLoopbackCapture(
        AudioLoopbackCaptureCallbacks callbacks,
        AudioLoopbackCaptureOptions options = {});
    AudioLoopbackCapture(AudioLoopbackCaptureCallbacks callbacks,
        AudioLoopbackCaptureOptions options, AudioLoopbackPacketCallback onPacket);
    ~AudioLoopbackCapture();

    AudioLoopbackCapture(const AudioLoopbackCapture&) = delete;
    AudioLoopbackCapture& operator=(const AudioLoopbackCapture&) = delete;
    AudioLoopbackCapture(AudioLoopbackCapture&&) = delete;
    AudioLoopbackCapture& operator=(AudioLoopbackCapture&&) = delete;

    static bool platform_supported();
    bool start();
    void stop();
    bool running() const;
    AudioLoopbackCaptureStatus status() const;

    bool captures_process_tree() const;

    bool set_mode(AudioLoopbackCaptureMode mode);
    std::uint32_t target_process_id() const;


    bool set_target_process_id(std::uint32_t processId);
    bool set_target_process_id(std::uint32_t processId, std::string_view application);

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
