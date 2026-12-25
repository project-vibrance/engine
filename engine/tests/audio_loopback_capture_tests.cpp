// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/audio/loopback_capture.h>
#include <vibranceUI/audio/spectrum.h>
#include "../src/audio/loopback_verification.h"

#include <array>
#include <iostream>
#include <string_view>

#if defined(_WIN32)
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <initguid.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <mmdeviceapi.h>
#include <atomic>
#include <chrono>
#include <cmath>
#include <string>
#include <thread>
#endif

namespace
{
    bool expect(bool condition, std::string_view message)
    {
        if (!condition)
        {
            std::cerr << "audio loopback capture test failed: "
                << message << '\n';
        }
        return condition;
    }

    bool check_reference_comparison()
    {
        constexpr std::size_t frameBytes = 4u;
        constexpr std::size_t referenceOffset = 32u;
        std::array<std::byte, 100> reference {};
        std::array<std::byte, 180> captured {};
        for (std::size_t i = 0; i < reference.size(); ++i)
        {
            reference[i] = static_cast<std::byte>(i + 1u);
            captured[referenceOffset + i] = reference[i];
        }
        const auto compare = [&](std::span<const std::byte> samples,
            std::span<const std::size_t> gaps = {}) {
            return compare_loopback_reference(samples, reference, frameBytes, gaps);
        };
        bool passed = expect(compare(captured) == AudioLoopbackVerification::eBitPerfect,
            "the reference must match across a leading capture delay");
        const std::array leadingGap { referenceOffset };
        passed &= expect(compare(captured, leadingGap) == AudioLoopbackVerification::eBitPerfect,
            "a gap before the reference must not invalidate it");
        const std::array referenceGap { referenceOffset + 72u };
        passed &= expect(compare(captured, referenceGap) == AudioLoopbackVerification::eChanged,
            "a gap during the reference must invalidate it");
        passed &= expect(compare(std::span(captured).first(120)) == AudioLoopbackVerification::eInconclusive,
            "a partial reference cannot verify the capture");
        captured[referenceOffset + 77u] ^= std::byte { 1 };
        passed &= expect(compare(captured) == AudioLoopbackVerification::eChanged,
            "a single changed sample must invalidate the match");
        captured[referenceOffset] = std::byte {};
        passed &= expect(compare(captured) == AudioLoopbackVerification::eInconclusive,
            "a missing alignment marker cannot verify the capture");

        std::array<float, 160> referenceSamples {};
        std::array<float, 240> changedSamples {};
        std::uint32_t seed = 42u;
        for (std::size_t i = 0; i < referenceSamples.size(); ++i)
        {
            seed = seed * 1664525u + 1013904223u;
            referenceSamples[i] = static_cast<float>(seed >> 24u) - 127.0f;
            changedSamples[i + 40u] = referenceSamples[i] * 0.5f;
        }
        const auto referenceBytes = std::as_bytes(std::span(referenceSamples));
        const auto changedBytes = std::as_bytes(std::span(changedSamples));
        const AudioLoopbackFormat monoFloat { 48000u, 1u, 32u, 4u, true };
        passed &= expect(recognise_loopback_reference(changedBytes, referenceBytes, monoFloat) &&
            compare_loopback_reference(changedBytes, referenceBytes, monoFloat.bytesPerFrame, {}) !=
                AudioLoopbackVerification::eBitPerfect,
            "a gain-adjusted signal may be recognised but never verified bit-perfect");
        changedSamples.fill(0.0f);
        passed &= expect(!recognise_loopback_reference(changedBytes, referenceBytes, monoFloat),
            "silence must not be recognised as the reference signal");
        return passed;
    }

#if defined(_WIN32)
    constexpr std::array renderGains { 0.05f, 0.50f, 0.90f };

    struct SilentRenderer
    {
        IMMDeviceEnumerator* enumerator = nullptr;
        IMMDevice* endpoint = nullptr;
        IAudioClient* client = nullptr;
        IAudioRenderClient* renderer = nullptr;
        ISimpleAudioVolume* volume = nullptr;
        WAVEFORMATEX* format = nullptr;
        UINT32 bufferFrames = 0;

        ~SilentRenderer()
        {
            if (client) client->Stop();
            if (volume) volume->Release();
            if (renderer) renderer->Release();
            if (client) client->Release();
            if (format) CoTaskMemFree(format);
            if (endpoint) endpoint->Release();
            if (enumerator) enumerator->Release();
        }
        bool refill()
        {
            UINT32 padding = 0;
            if (FAILED(client->GetCurrentPadding(&padding)) || padding > bufferFrames) return false;
            const auto frames = bufferFrames - padding;
            if (!frames) return true;
            BYTE* data = nullptr;
            return SUCCEEDED(renderer->GetBuffer(frames, &data)) &&
                SUCCEEDED(renderer->ReleaseBuffer(frames, AUDCLNT_BUFFERFLAGS_SILENT));
        }
        bool start()
        {
            GUID session {};
            return SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, nullptr,
                    CLSCTX_ALL, IID_IMMDeviceEnumerator, reinterpret_cast<void**>(&enumerator))) &&
                SUCCEEDED(enumerator->GetDefaultAudioEndpoint(eRender, eConsole, &endpoint)) &&
                SUCCEEDED(endpoint->Activate(IID_IAudioClient, CLSCTX_ALL, nullptr,
                    reinterpret_cast<void**>(&client))) &&
                SUCCEEDED(client->GetMixFormat(&format)) && SUCCEEDED(CoCreateGuid(&session)) &&
                SUCCEEDED(client->Initialize(AUDCLNT_SHAREMODE_SHARED, 0, 1000000, 0, format, &session)) &&
                SUCCEEDED(client->GetBufferSize(&bufferFrames)) &&
                SUCCEEDED(client->GetService(IID_IAudioRenderClient, reinterpret_cast<void**>(&renderer))) &&
                SUCCEEDED(client->GetService(__uuidof(ISimpleAudioVolume), reinterpret_cast<void**>(&volume))) &&
                refill() && SUCCEEDED(client->Start());
        }
    };

    struct TestProcess
    {
        HANDLE handle = nullptr;
        DWORD pid = 0u;

        ~TestProcess() { if (handle) CloseHandle(handle); }

        bool start(std::wstring_view argument)
        {
            wchar_t path[32768] {};
            const DWORD size = GetModuleFileNameW(nullptr, path, static_cast<DWORD>(std::size(path)));
            if (size == 0u || size >= std::size(path)) return false;
            std::wstring command = L"\"" + std::wstring(path, size) + L"\" " + std::wstring(argument);
            STARTUPINFOW startup {};
            startup.cb = sizeof(startup);
            PROCESS_INFORMATION process {};
            if (!CreateProcessW(path, command.data(), nullptr, nullptr, FALSE, CREATE_NO_WINDOW,
                nullptr, nullptr, &startup, &process)) return false;
            CloseHandle(process.hThread);
            handle = process.hProcess;
            pid = process.dwProcessId;
            return true;
        }

        int wait(DWORD milliseconds) const
        {
            DWORD result = 1u;
            if (WaitForSingleObject(handle, milliseconds) != WAIT_OBJECT_0 ||
                !GetExitCodeProcess(handle, &result)) return 1;
            return static_cast<int>(result);
        }
    };

    int render_silent()
    {
        if (FAILED(CoInitializeEx(nullptr, COINIT_MULTITHREADED))) return 77;
        int result = 77;
        {
            SilentRenderer source;
            if (source.start())
            {
                result = 0;
                for (const float gain : renderGains)
                {
                    if (FAILED(source.volume->SetMasterVolume(gain, nullptr)))
                    {
                        result = 1;
                        break;
                    }
                    const auto deadline = std::chrono::steady_clock::now() + std::chrono::milliseconds(700);
                    while (std::chrono::steady_clock::now() < deadline)
                    {
                        if (!source.refill())
                        {
                            result = 1;
                            break;
                        }
                        std::this_thread::sleep_for(std::chrono::milliseconds(5));
                    }
                    if (result) break;
                }
            }
        }
        CoUninitialize();
        return result;
    }

    int check_process_capture_format()
    {
        TestProcess source;
        if (!source.start(L"--render-host")) return 1;
        std::atomic<unsigned> packets = 0u;
        std::atomic<unsigned> observedGains = 0u;
        std::atomic<bool> correctRate = true, silent = true;
        AudioLoopbackCapture capture(AudioLoopbackCaptureCallbacks {
            [&](std::span<const float> samples, float rate) {
                if (rate != 48000.0f) correctRate = false;
                for (const auto sample : samples) if (sample != 0.0f) silent = false;
                ++packets;
            },
            {},
            [&](float gain) {
                for (std::size_t i = 0; i < renderGains.size(); ++i)
                    if (std::abs(renderGains[i] - gain) < 0.001f) observedGains.fetch_or(1u << i);
            }
        }, { AudioLoopbackCaptureMode::eProcessTree, 0u });
        if (!capture.start()) return 1;
        std::this_thread::sleep_for(std::chrono::milliseconds(30));
        if (!capture.set_target_process_id(source.pid)) return 1;
        const int result = source.wait(8000u);
        const auto status = capture.status();
        const bool parked = capture.set_target_process_id(0u) && capture.status().framesCaptured == 0u;
        capture.stop();
        if (result != 0) return result;
        return expect(parked, "clearing the process filter must park capture") &&
            expect(packets >= 4, "the child process must wake capture and deliver loopback packets") &&
            expect(correctRate, "Windows process capture must deliver 48 kHz audio") &&
            expect(status.format == AudioLoopbackFormat { 48000u, 2u, 32u, 8u, true } &&
                status.framesCaptured > 0u, "capture status must report the raw stereo float format") &&
            expect(silent, "the process tree must contain only the silent fixture") &&
            expect(observedGains == (1u << renderGains.size()) - 1u,
                "process-tree capture must report the rendering child's gain at 5%, 50% and 90%") ? 0 : 1;
    }
#endif
}

int main(int argc, char** argv)
{
#if defined(_WIN32)
    if (argc > 1)
    {
        const std::string_view argument = argv[1];
        if (argument == "--verify-system-capture" || argument == "--verify-process-capture")
        {
            const auto mode = argument == "--verify-process-capture" ? AudioLoopbackCaptureMode::eProcessTree :
                AudioLoopbackCaptureMode::eSystemOutput;
            const auto result = verify_audio_loopback_capture(mode);
            switch (result)
            {
                case AudioLoopbackVerification::eBitPerfect: std::cout << "Bit-perfect capture\n"; return 0;
                case AudioLoopbackVerification::eChanged: std::cerr << "Capture changed the reference\n"; break;
                case AudioLoopbackVerification::eInconclusive: std::cerr << "Reference match inconclusive\n"; break;
                case AudioLoopbackVerification::eUnavailable: std::cerr << "Capture test unavailable\n"; break;
            }
            return 1;
        }
        if (argument == "--process-format") return check_process_capture_format();
        if (argument == "--render-silent") return render_silent();
        if (argument == "--render-host")
        {
            TestProcess renderer;
            return renderer.start(L"--render-silent") ? renderer.wait(6000u) : 1;
        }
    }
#endif
    bool passed = check_reference_comparison();
    AudioSpectrumProcessor spectrum;

    AudioLoopbackCapture systemCapture(spectrum);
    passed &= expect(
        !systemCapture.captures_process_tree(),
        "system output should be the reusable default");
    passed &= expect(
        !systemCapture.set_target_process_id(42u),
        "system capture should ignore process targets");

    AudioLoopbackCaptureOptions processOptions;
    processOptions.mode = AudioLoopbackCaptureMode::eProcessTree;
    AudioLoopbackCapture processCapture(spectrum, processOptions);
    passed &= expect(
        processCapture.captures_process_tree(),
        "process-tree mode should be explicit");
    passed &= expect(
        processCapture.set_target_process_id(42u),
        "the first process target should report a change");
    passed &= expect(
        !processCapture.set_target_process_id(42u),
        "repeating a process target should remain inert");
    passed &= expect(
        processCapture.target_process_id() == 42u,
        "the selected process should be observable");
    passed &= expect(processCapture.set_mode(AudioLoopbackCaptureMode::eSystemOutput) &&
        !processCapture.captures_process_tree(), "capture scope must switch to the system mix");
    passed &= expect(!processCapture.set_mode(AudioLoopbackCaptureMode::eSystemOutput),
        "repeating the selected capture scope must remain inert");
    passed &= expect(processCapture.set_mode(AudioLoopbackCaptureMode::eProcessTree) &&
        processCapture.captures_process_tree() && processCapture.target_process_id() == 42u,
        "restoring process capture must retain the selected process");

    AudioLoopbackCapture emptyCapture(AudioLoopbackCaptureCallbacks {});
    passed &= expect(
        !emptyCapture.start(),
        "capture should reject a missing sample consumer");

#if defined(_WIN32) || defined(__APPLE__) || defined(VIBRANCE_HAS_PULSE)
    processCapture.set_target_process_id(0u);
    passed &= expect(
        AudioLoopbackCapture::platform_supported(),
        "The configured platform should expose its loopback backend");
    passed &= expect(
        processCapture.start(),
        "a valid platform capture should start");
    passed &= expect(
        processCapture.running(),
        "a started capture should report running");
    passed &= expect(
        processCapture.start(),
        "repeated start should be idempotent");
    processCapture.stop();
    passed &= expect(
        !processCapture.running(),
        "stop should clear running state");
    passed &= expect(
        processCapture.start(),
        "a stopped capture should restart");
    processCapture.stop();
#else
    passed &= expect(
        !AudioLoopbackCapture::platform_supported(),
        "unsupported platforms should report their capability");
    passed &= expect(
        !processCapture.start(),
        "unsupported platforms should fail start without spawning a worker");
    passed &= expect(
        !processCapture.running(),
        "a failed start should not report a running capture");
#endif

    return passed ? 0 : 1;
}
