// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/audio/loopback_capture.h>

#if defined(_WIN32)
#include "loopback_verification.h"

#define NOMINMAX
#include <windows.h>
#include <audioclient.h>
#include <mmdeviceapi.h>
#include <wrl/client.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <thread>
#include <vector>

namespace
{
    using Microsoft::WRL::ComPtr;
    using namespace std::chrono_literals;

    struct VerificationRun
    {
        static inline std::atomic_flag running {};
        ~VerificationRun() { running.clear(); }
    };

    struct ComApartment
    {
        HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        ~ComApartment() { if (SUCCEEDED(result)) CoUninitialize(); }
    };

    struct ReferenceRenderer
    {
        ComPtr<IAudioClient> client;
        ComPtr<IAudioRenderClient> writer;
        WAVEFORMATEX* endpointFormat = nullptr;
        UINT32 bufferFrames = 0u;

        ~ReferenceRenderer()
        {
            if (client) client->Stop();
            CoTaskMemFree(endpointFormat);
        }

        bool initialise(AudioLoopbackCaptureMode mode, const AudioLoopbackFormat& format)
        {
            ComPtr<IMMDeviceEnumerator> devices;
            ComPtr<IMMDevice> endpoint;
            if (FAILED(CoCreateInstance(CLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL,
                    IID_PPV_ARGS(&devices))) ||
                FAILED(devices->GetDefaultAudioEndpoint(eRender, eConsole, &endpoint)) ||
                FAILED(endpoint->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                    reinterpret_cast<void**>(client.GetAddressOf()))) ||
                FAILED(client->GetMixFormat(&endpointFormat))) return false;

            const auto& native = *endpointFormat;
            WAVEFORMATEX processFormat {};
            processFormat.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
            processFormat.nChannels = format.channels;
            processFormat.nSamplesPerSec = format.sampleRateHz;
            processFormat.wBitsPerSample = format.bitsPerSample;
            processFormat.nBlockAlign = format.bytesPerFrame;
            processFormat.nAvgBytesPerSec = format.sampleRateHz * format.bytesPerFrame;
            const bool processOnly = mode == AudioLoopbackCaptureMode::eProcessTree;
            if (!processOnly && (native.nChannels != format.channels ||
                    native.wBitsPerSample != format.bitsPerSample ||
                    native.nBlockAlign != format.bytesPerFrame ||
                    native.nSamplesPerSec != format.sampleRateHz)) return false;

            GUID session {};
            const DWORD flags = processOnly
                ? AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM | AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY : 0u;
            return SUCCEEDED(CoCreateGuid(&session)) &&
                SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, flags, 1000000, 0,
                    processOnly ? &processFormat : endpointFormat, &session)) &&
                SUCCEEDED(client->GetBufferSize(&bufferFrames)) && bufferFrames != 0u &&
                SUCCEEDED(client->GetService(IID_PPV_ARGS(&writer)));
        }

        bool play(std::span<const std::byte> signal, const AudioLoopbackFormat& format)
        {
            const auto leadFrames = format.sampleRateHz / 10u;
            const auto signalFrames = signal.size() / format.bytesPerFrame;
            const auto totalFrames = leadFrames + signalFrames + format.sampleRateHz / 5u;
            std::size_t written = 0u;
            const auto deadline = std::chrono::steady_clock::now() + 2s;
            while (std::chrono::steady_clock::now() < deadline)
            {
                UINT32 padding = 0u;
                if (written != 0u && FAILED(client->GetCurrentPadding(&padding))) return false;
                if (written == totalFrames && padding == 0u) return true;
                if (padding > bufferFrames) return false;
                const auto frames = static_cast<UINT32>(std::min<std::size_t>(
                    bufferFrames - padding, totalFrames - written));
                if (frames != 0u)
                {
                    BYTE* buffer = nullptr;
                    if (FAILED(writer->GetBuffer(frames, &buffer))) return false;
                    std::memset(buffer, 0, std::size_t(frames) * format.bytesPerFrame);
                    const auto signalStart = std::max<std::size_t>(written, leadFrames);
                    const auto signalEnd = std::min(written + frames, leadFrames + signalFrames);
                    if (signalStart < signalEnd)
                    {
                        std::memcpy(buffer + (signalStart - written) * format.bytesPerFrame,
                            signal.data() + (signalStart - leadFrames) * format.bytesPerFrame,
                            (signalEnd - signalStart) * format.bytesPerFrame);
                    }
                    if (FAILED(writer->ReleaseBuffer(frames, 0)) ||
                        (written == 0u && FAILED(client->Start()))) return false;
                    written += frames;
                }
                std::this_thread::sleep_for(5ms);
            }
            return false;
        }
    };

    std::vector<std::byte> reference_signal(const AudioLoopbackFormat& format)
    {
        const auto sampleBytes = format.bitsPerSample / 8u;
        const bool supported = format.floatingPoint ? format.bitsPerSample == 32u :
            format.bitsPerSample == 16u || format.bitsPerSample == 24u || format.bitsPerSample == 32u;
        if (!supported || format.channels == 0u || format.bytesPerFrame != sampleBytes * format.channels)
            return {};
        const auto frames = format.sampleRateHz / 12u;
        std::vector<std::byte> signal(std::size_t(frames) * format.bytesPerFrame);
        std::uint32_t state = 0xd236c25fu;
        for (std::size_t offset = 0; offset < signal.size(); offset += sampleBytes)
        {
            state ^= state << 13;
            state ^= state >> 17;
            state ^= state << 5;
            const auto level = static_cast<std::int32_t>(state >> 26) * 2 - 63;
            if (format.floatingPoint)
            {
                const auto sample = static_cast<float>(level) / 4096.0f;
                std::memcpy(signal.data() + offset, &sample, sampleBytes);
            }
            else
            {
                const auto sample = static_cast<std::uint32_t>(level) << (format.bitsPerSample - 13u);
                std::memcpy(signal.data() + offset, &sample, sampleBytes);
            }
        }
        return signal;
    }
}
#endif

AudioLoopbackVerification verify_audio_loopback_capture([[maybe_unused]] AudioLoopbackCaptureMode mode)
{
#if defined(_WIN32)
    if (VerificationRun::running.test_and_set()) return AudioLoopbackVerification::eUnavailable;
    const VerificationRun run;
    const ComApartment apartment;
    if (FAILED(apartment.result) && apartment.result != RPC_E_CHANGED_MODE)
        return AudioLoopbackVerification::eUnavailable;

    AudioLoopbackFormat receivedFormat;
    std::vector<std::byte> captured;
    std::vector<std::size_t> gaps;
    bool captureFull = false;
    AudioLoopbackCapture capture({ {}, [&] { gaps.push_back(captured.size()); }, {} },
        { mode, GetCurrentProcessId() },
        [&](std::span<const std::byte> bytes, const AudioLoopbackFormat& format,
            std::uint32_t frames, bool discontinuity) {
            if (captureFull) return;
            if (receivedFormat.sampleRateHz == 0u) receivedFormat = format;
            if (receivedFormat != format || format.bytesPerFrame == 0u)
            {
                captureFull = true;
                return;
            }
            const auto packetSize = std::size_t(frames) * format.bytesPerFrame;
            if (captured.size() + packetSize > std::size_t(format.sampleRateHz) * format.bytesPerFrame * 4u)
            {
                captureFull = true;
                return;
            }
            if (discontinuity) gaps.push_back(captured.size());
            if (bytes.empty()) captured.resize(captured.size() + packetSize);
            else captured.insert(captured.end(), bytes.begin(), bytes.end());
        });
    if (!capture.start()) return AudioLoopbackVerification::eUnavailable;

    auto format = capture.status().format;
    const auto deadline = std::chrono::steady_clock::now() + 2s;
    while (format.sampleRateHz == 0u && capture.running() && std::chrono::steady_clock::now() < deadline)
    {
        std::this_thread::sleep_for(10ms);
        format = capture.status().format;
    }
    const auto reference = reference_signal(format);
    ReferenceRenderer renderer;
    if (reference.empty() || !renderer.initialise(mode, format) || !renderer.play(reference, format))
        return AudioLoopbackVerification::eUnavailable;

    capture.stop();
    if (receivedFormat != format) return AudioLoopbackVerification::eInconclusive;
    const auto result = compare_loopback_reference(captured, reference, format.bytesPerFrame, gaps);
    if (result == AudioLoopbackVerification::eInconclusive &&
        captured.size() >= reference.size() && recognise_loopback_reference(captured, reference, format))
        return AudioLoopbackVerification::eChanged;
    return result;
#else
    return AudioLoopbackVerification::eUnavailable;
#endif
}
