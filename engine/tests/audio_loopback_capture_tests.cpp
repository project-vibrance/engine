// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/audio/loopback_capture.h>
#include <vibranceUI/audio/spectrum.h>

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
#include <array>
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
        }, { AudioLoopbackCaptureMode::eProcessTree, source.pid });
        if (!capture.start()) return 1;
        const int result = source.wait(8000u);
        capture.stop();
        if (result != 0) return result;
        return expect(packets >= 4, "the child process must deliver loopback packets") &&
            expect(correctRate, "Windows process capture must deliver 48 kHz audio") &&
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
        if (argument == "--process-format") return check_process_capture_format();
        if (argument == "--render-silent") return render_silent();
        if (argument == "--render-host")
        {
            TestProcess renderer;
            return renderer.start(L"--render-silent") ? renderer.wait(6000u) : 1;
        }
    }
#endif
    bool passed = true;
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
