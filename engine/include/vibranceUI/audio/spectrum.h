// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/export.h>

#include <cstddef>
#include <memory>
#include <span>
#include <vector>



struct AudioSpectrumOptions
{
    std::size_t bandCount = 6u;
    float minimumFrequencyHz = 20.0f;
    float maximumFrequencyHz = 6000.0f;
    std::vector<float> bandWeights {
        1.0f,
        0.9f,
        1.15f,
        1.2f,
        1.6f,
        1.8f
    };

    float decibelFloor = -70.0f;
    float decibelRange = 60.0f;
    float quietThreshold = 0.015f;
    float outputGain = 1.0f;
    float attackRate = 60.0f;
    float releaseRate = 20.0f;
    float maximumChangePerSecond = 18.0f;
    std::size_t lowBandCount = 2u;
    float lowBandCompression = 2.2f;
    float highBandCompression = 1.4f;



    float normalisationPeakTarget = 0.0f;
};




struct AudioSpectrumBandEnvelope
{
    float minimumFrequencyHz = 20.0f;
    float maximumFrequencyHz = 6000.0f;
    float decibelFloor = -70.0f;
    float decibelRange = 60.0f;
    float responseExponent = 1.0f;
    float attackSeconds = 0.035f;
    float releaseSeconds = 0.020f;
    float energySmoothingSeconds = 0.0f;
};

struct AudioSpectrumEnvelopeOptions
{
    std::span<const AudioSpectrumBandEnvelope> bands;
    float delaySeconds = 0.0f;
};

class VIBRANCE_ENGINE_API AudioSpectrumProcessor
{
public:
    static constexpr std::size_t kFftLength = 1024u;

    explicit AudioSpectrumProcessor(
        AudioSpectrumOptions options = {},
        float sampleRateHz = 44100.0f);
    AudioSpectrumProcessor(AudioSpectrumOptions options,
        AudioSpectrumEnvelopeOptions envelope, float sampleRateHz = 44100.0f);
    ~AudioSpectrumProcessor();

    AudioSpectrumProcessor(const AudioSpectrumProcessor&) = delete;
    AudioSpectrumProcessor& operator=(const AudioSpectrumProcessor&) = delete;
    AudioSpectrumProcessor(AudioSpectrumProcessor&&) noexcept;
    AudioSpectrumProcessor& operator=(AudioSpectrumProcessor&&) noexcept;


    void set_normalisation_enabled(bool enabled);
    void set_source_volume(float volume);
    void set_sample_rate(float sampleRateHz);
    float sample_rate() const;
    std::size_t band_count() const;

    void push_sample(float monoSample);
    void push_samples(std::span<const float> monoSamples);
    void update(double deltaSeconds);

    std::vector<float> levels() const;
    std::size_t copy_levels(std::span<float> destination) const;



    void clear_levels();
    void reset();

private:
    struct Impl;
    std::unique_ptr<Impl> impl;
};
