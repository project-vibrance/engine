// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/audio/loopback_capture.h>

#include <bit>
#include <cstring>
#include <vector>

inline AudioLoopbackVerification compare_loopback_reference(std::span<const std::byte> captured,
    std::span<const std::byte> reference, std::size_t bytesPerFrame,
    std::span<const std::size_t> discontinuities)
{
    constexpr std::size_t markerFrames = 16u;
    const auto markerSize = markerFrames * bytesPerFrame;
    if (bytesPerFrame == 0u || reference.size() <= markerSize || captured.size() < markerSize)
        return AudioLoopbackVerification::eInconclusive;

    for (std::size_t offset = 0; offset <= captured.size() - markerSize; offset += bytesPerFrame)
    {
        if (std::memcmp(captured.data() + offset, reference.data(), markerSize) != 0) continue;
        const auto end = offset + reference.size();
        for (const auto gap : discontinuities)
            if (gap > offset && gap < end) return AudioLoopbackVerification::eChanged;
        if (end > captured.size()) return AudioLoopbackVerification::eInconclusive;
        return std::memcmp(captured.data() + offset, reference.data(), reference.size()) == 0
            ? AudioLoopbackVerification::eBitPerfect : AudioLoopbackVerification::eChanged;
    }
    return AudioLoopbackVerification::eInconclusive;
}

inline float loopback_reference_sample(const std::byte* data, const AudioLoopbackFormat& format)
{
    if (format.floatingPoint)
    {
        float value;
        std::memcpy(&value, data, sizeof(value));
        return value;
    }
    std::uint32_t value = 0u;
    std::memcpy(&value, data, format.bitsPerSample / 8u);
    const auto sample = std::bit_cast<std::int32_t>(value << (32u - format.bitsPerSample));
    return static_cast<float>(sample) / 2147483648.0f;
}

inline bool recognise_loopback_reference(std::span<const std::byte> captured,
    std::span<const std::byte> reference, const AudioLoopbackFormat& format)
{
    constexpr std::size_t markerFrames = 128u;
    constexpr float minimumCorrelationSquared = 0.81f;
    const auto stride = format.bytesPerFrame;
    if (stride == 0u || captured.size() / stride < markerFrames || reference.size() / stride < markerFrames)
        return false;

    std::vector<float> samples(captured.size() / stride);
    for (std::size_t i = 0; i < samples.size(); ++i)
        samples[i] = loopback_reference_sample(captured.data() + i * stride, format);

    float marker[markerFrames];
    float referencePower = 0.0f;
    for (std::size_t i = 0; i < markerFrames; ++i)
    {
        marker[i] = loopback_reference_sample(reference.data() + i * stride, format);
        referencePower += marker[i] * marker[i];
    }
    const float powerThreshold = referencePower * minimumCorrelationSquared;
    for (std::size_t start = 0; start <= samples.size() - markerFrames; ++start)
    {
        float samplePower = 0.0f;
        float correlation = 0.0f;
        for (std::size_t i = 0; i < markerFrames; ++i)
        {
            const float sample = samples[start + i];
            samplePower += sample * sample;
            correlation += sample * marker[i];
        }
        if (samplePower > 0.0f && correlation * correlation > samplePower * powerThreshold)
            return true;
    }
    return false;
}
