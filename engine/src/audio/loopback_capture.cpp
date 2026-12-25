// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include <vibranceUI/audio/loopback_capture.h>
#include <vibranceUI/audio/spectrum.h>

#include <algorithm>
#include <atomic>
#include <chrono>
#include <cstddef>
#include <cstdint>
#include <mutex>
#include <new>
#include <thread>
#include <utility>
#include <vector>

#ifdef __APPLE__
#include "loopback_capture_macos.h"
#elif defined(VIBRANCE_HAS_PULSE)
#include "loopback_capture_unix.h"
#endif

#ifdef _WIN32
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>
#include <initguid.h>
#include <audioclient.h>
#include <audiopolicy.h>
#include <cmath>
#include <mmdeviceapi.h>
#include <mmreg.h>
#include <propidl.h>
#include <tlhelp32.h>
#endif

namespace
{
#ifdef _WIN32
    template <typename T>
    void release_com(T*& value)
    {
        if (value)
        {
            value->Release();
            value = nullptr;
        }
    }

    class SourceVolumeEvents final : public IAudioSessionEvents
    {
    public:
        std::atomic<float> volume { 1.0f };
        std::atomic<AudioSessionState> state { AudioSessionStateInactive };

        HRESULT STDMETHODCALLTYPE QueryInterface(REFIID id, void** result) override
        {
            if (!result) return E_POINTER;
            *result = nullptr;
            if (IsEqualIID(id, IID_IUnknown) || IsEqualIID(id, __uuidof(IAudioSessionEvents)))
            {
                *result = static_cast<IAudioSessionEvents*>(this);
                AddRef();
                return S_OK;
            }
            return E_NOINTERFACE;
        }
        ULONG STDMETHODCALLTYPE AddRef() override { return ++references; }
        ULONG STDMETHODCALLTYPE Release() override
        {
            const ULONG count = --references;
            if (!count) delete this;
            return count;
        }
        HRESULT STDMETHODCALLTYPE OnSimpleVolumeChanged(float value, BOOL muted, LPCGUID) override
        {
            volume.store(muted ? 0.0f : value);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnStateChanged(AudioSessionState value) override
        {
            state.store(value);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnSessionDisconnected(AudioSessionDisconnectReason) override
        {
            state.store(AudioSessionStateExpired);
            return S_OK;
        }
        HRESULT STDMETHODCALLTYPE OnDisplayNameChanged(LPCWSTR, LPCGUID) override { return S_OK; }
        HRESULT STDMETHODCALLTYPE OnIconPathChanged(LPCWSTR, LPCGUID) override { return S_OK; }
        HRESULT STDMETHODCALLTYPE OnChannelVolumeChanged(DWORD, float[], DWORD, LPCGUID) override { return S_OK; }
        HRESULT STDMETHODCALLTYPE OnGroupingParamChanged(LPCGUID, LPCGUID) override { return S_OK; }

    private:
        std::atomic<ULONG> references { 1u };
    };

    std::vector<DWORD> audio_process_tree(DWORD root)
    {
        std::vector<DWORD> processes { root };
        const HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0u);
        if (snapshot == INVALID_HANDLE_VALUE) return processes;
        PROCESSENTRY32W process {};
        process.dwSize = sizeof(process);
        std::vector<std::pair<DWORD, DWORD>> parents;
        for (BOOL available = Process32FirstW(snapshot, &process); available;
            available = Process32NextW(snapshot, &process))
            parents.emplace_back(process.th32ProcessID, process.th32ParentProcessID);
        CloseHandle(snapshot);

        for (std::size_t i = 0; i < processes.size(); ++i)
            for (const auto& [pid, parent] : parents)
                if (pid != 0u && parent == processes[i] &&
                    std::ranges::find(processes, pid) == processes.end())
                    processes.push_back(pid);
        return processes;
    }

    struct SourceSessionVolume
    {
        struct Session
        {
            IAudioSessionControl* control = nullptr;
            ISimpleAudioVolume* gain = nullptr;
            SourceVolumeEvents* events = nullptr;
        };
        std::vector<Session> cached;
        std::chrono::steady_clock::time_point nextDiscovery {};
        std::chrono::milliseconds discoveryRetry { 200 };

        ~SourceSessionVolume() { clear(); }
        SourceSessionVolume() = default;
        SourceSessionVolume(const SourceSessionVolume&) = delete;
        SourceSessionVolume& operator=(const SourceSessionVolume&) = delete;

        void clear()
        {
            for (Session& session : cached)
            {
                if (session.events)
                    session.control->UnregisterAudioSessionNotification(session.events);
                release_com(session.events);
                release_com(session.gain);
                release_com(session.control);
            }
            cached.clear();
        }

        float read(DWORD processId)
        {
            if (!processId) return 1.0f;
            const auto now = std::chrono::steady_clock::now();
            if (now >= nextDiscovery)
            {
                discover(processId);
                if (cached.empty())
                {
                    nextDiscovery = now + discoveryRetry;
                    discoveryRetry = std::min(discoveryRetry * 2, std::chrono::milliseconds(2000));
                }
                else
                {
                    nextDiscovery = now + std::chrono::seconds(2);
                    discoveryRetry = std::chrono::milliseconds(200);
                }
            }
            float volume = 1.0f;
            bool found = false;
            bool ambiguous = false;
            for (const Session& session : cached)
            {
                float value = 1.0f;
                BOOL muted = FALSE;
                AudioSessionState state = AudioSessionStateInactive;
                if (session.events)
                {
                    state = session.events->state.load();
                    value = session.events->volume.load();
                }
                else if (FAILED(session.control->GetState(&state)) ||
                    FAILED(session.gain->GetMasterVolume(&value)) || FAILED(session.gain->GetMute(&muted)))
                {
                    nextDiscovery = std::min(nextDiscovery, now + std::chrono::milliseconds(400));
                    continue;
                }
                if (state == AudioSessionStateExpired)
                    nextDiscovery = std::min(nextDiscovery, now + std::chrono::milliseconds(400));
                if (state != AudioSessionStateActive) continue;
                if (muted) value = 0.0f;
                if (found && std::abs(volume - value) > 0.0001f) ambiguous = true;
                volume = value;
                found = true;
            }
            return found && !ambiguous ? volume : 1.0f;
        }

        void discover(DWORD processId)
        {
            clear();
            const auto processes = audio_process_tree(processId);
            IMMDeviceEnumerator* enumerator = nullptr;
            IMMDeviceCollection* devices = nullptr;
            if (SUCCEEDED(CoCreateInstance(CLSID_MMDeviceEnumerator, nullptr, CLSCTX_ALL,
                    IID_IMMDeviceEnumerator, reinterpret_cast<void**>(&enumerator))) &&
                SUCCEEDED(enumerator->EnumAudioEndpoints(eRender, DEVICE_STATE_ACTIVE, &devices)))
            {
                UINT count = 0;
                devices->GetCount(&count);
                for (UINT i = 0; i < count; ++i)
                {
                    IMMDevice* device = nullptr;
                    IAudioSessionManager2* manager = nullptr;
                    IAudioSessionEnumerator* sessions = nullptr;
                    if (SUCCEEDED(devices->Item(i, &device)) &&
                        SUCCEEDED(device->Activate(__uuidof(IAudioSessionManager2), CLSCTX_ALL,
                            nullptr, reinterpret_cast<void**>(&manager))) &&
                        SUCCEEDED(manager->GetSessionEnumerator(&sessions)))
                    {
                        int sessionCount = 0;
                        sessions->GetCount(&sessionCount);
                        for (int j = 0; j < sessionCount; ++j)
                        {
                            IAudioSessionControl* control = nullptr;
                            IAudioSessionControl2* identity = nullptr;
                            ISimpleAudioVolume* gain = nullptr;
                            DWORD pid = 0;
                            AudioSessionState state = AudioSessionStateInactive;
                            if (SUCCEEDED(sessions->GetSession(j, &control)) &&
                                SUCCEEDED(control->QueryInterface(__uuidof(IAudioSessionControl2),
                                    reinterpret_cast<void**>(&identity))) &&
                                SUCCEEDED(identity->GetProcessId(&pid)) &&
                                std::ranges::find(processes, pid) != processes.end() &&
                                SUCCEEDED(control->GetState(&state)) && state != AudioSessionStateExpired &&
                                SUCCEEDED(control->QueryInterface(__uuidof(ISimpleAudioVolume),
                                    reinterpret_cast<void**>(&gain))))
                            {
                                auto* events = new SourceVolumeEvents;
                                if (FAILED(control->RegisterAudioSessionNotification(events)))
                                {
                                    release_com(events);
                                }
                                else
                                {
                                    float volume = 1.0f;
                                    BOOL muted = FALSE;
                                    gain->GetMasterVolume(&volume);
                                    gain->GetMute(&muted);
                                    control->GetState(&state);
                                    events->OnSimpleVolumeChanged(volume, muted, nullptr);
                                    events->OnStateChanged(state);
                                }
                                cached.push_back({ control, gain, events });
                                control = nullptr;
                                gain = nullptr;
                            }
                            release_com(gain);
                            release_com(identity);
                            release_com(control);
                        }
                    }
                    release_com(sessions);
                    release_com(manager);
                    release_com(device);
                }
            }
            release_com(devices);
            release_com(enumerator);
        }
    };

    enum AudioClientActivationType : std::uint32_t
    {
        kAudioClientActivationDefault = 0u,
        kAudioClientActivationProcessLoopback = 1u
    };

    enum ProcessLoopbackMode : std::uint32_t
    {
        kProcessLoopbackIncludeTargetProcessTree = 0u,
        kProcessLoopbackExcludeTargetProcessTree = 1u
    };



    struct AudioClientProcessLoopbackParams
    {
        DWORD targetProcessId = 0u;
        ProcessLoopbackMode processLoopbackMode =
            kProcessLoopbackIncludeTargetProcessTree;
    };

    struct AudioClientActivationParams
    {
        AudioClientActivationType activationType =
            kAudioClientActivationDefault;
        AudioClientProcessLoopbackParams processLoopbackParams {};
    };

    constexpr wchar_t kVirtualAudioDeviceProcessLoopback[] =
        L"VAD\\Process_Loopback";

    class AudioInterfaceActivationHandler final :
        public IActivateAudioInterfaceCompletionHandler
    {
    public:
        AudioInterfaceActivationHandler()
        {
            completionEvent = CreateEventW(nullptr, TRUE, FALSE, nullptr);
            CoCreateFreeThreadedMarshaler(
                static_cast<IUnknown*>(this),
                &freeThreadedMarshaler);
        }

        ~AudioInterfaceActivationHandler()
        {
            release_com(audioClient);
            release_com(freeThreadedMarshaler);
            if (completionEvent)
            {
                CloseHandle(completionEvent);
            }
        }

        HRESULT STDMETHODCALLTYPE QueryInterface(
            REFIID interfaceId,
            void** result) override
        {
            if (!result)
            {
                return E_POINTER;
            }
            *result = nullptr;
            if (IsEqualIID(interfaceId, IID_IUnknown) ||
                IsEqualIID(
                    interfaceId,
                    IID_IActivateAudioInterfaceCompletionHandler))
            {
                *result = static_cast<
                    IActivateAudioInterfaceCompletionHandler*>(this);
                AddRef();
                return S_OK;
            }
            if (freeThreadedMarshaler)
            {
                return freeThreadedMarshaler->QueryInterface(
                    interfaceId,
                    result);
            }
            return E_NOINTERFACE;
        }

        ULONG STDMETHODCALLTYPE AddRef() override
        {
            return ++referenceCount;
        }

        ULONG STDMETHODCALLTYPE Release() override
        {
            const ULONG remaining = --referenceCount;
            if (remaining == 0u)
            {
                delete this;
            }
            return remaining;
        }

        HRESULT STDMETHODCALLTYPE ActivateCompleted(
            IActivateAudioInterfaceAsyncOperation* operation) override
        {
            HRESULT activation = E_UNEXPECTED;
            IUnknown* activatedInterface = nullptr;
            HRESULT callResult = operation ? operation->GetActivateResult(
                &activation,
                &activatedInterface) : E_POINTER;
            if (SUCCEEDED(callResult) && SUCCEEDED(activation) &&
                activatedInterface)
            {
                callResult = activatedInterface->QueryInterface(
                    IID_IAudioClient,
                    reinterpret_cast<void**>(&audioClient));
            }
            release_com(activatedInterface);
            activationResult = FAILED(callResult) ? callResult : activation;
            if (completionEvent)
            {
                SetEvent(completionEvent);
            }
            return S_OK;
        }

        HANDLE event_handle() const
        {
            return completionEvent;
        }

        HRESULT result() const
        {
            return activationResult;
        }

        IAudioClient* detach_audio_client()
        {
            IAudioClient* result = audioClient;
            audioClient = nullptr;
            return result;
        }

    private:
        std::atomic<ULONG> referenceCount { 1u };
        IUnknown* freeThreadedMarshaler = nullptr;
        IAudioClient* audioClient = nullptr;
        HANDLE completionEvent = nullptr;
        HRESULT activationResult = E_PENDING;
    };

    HRESULT activate_process_audio_client(
        DWORD processId,
        IAudioClient** audioClient)
    {
        if (!audioClient || processId == 0u)
        {
            return E_INVALIDARG;
        }
        *audioClient = nullptr;
        auto* handler = new (std::nothrow)
            AudioInterfaceActivationHandler();
        if (!handler)
        {
            return E_OUTOFMEMORY;
        }
        if (!handler->event_handle())
        {
            const HRESULT result = HRESULT_FROM_WIN32(GetLastError());
            handler->Release();
            return result;
        }

        AudioClientActivationParams params {};
        params.activationType = kAudioClientActivationProcessLoopback;
        params.processLoopbackParams.targetProcessId = processId;
        params.processLoopbackParams.processLoopbackMode =
            kProcessLoopbackIncludeTargetProcessTree;
        PROPVARIANT activationVariant {};
        activationVariant.vt = VT_BLOB;
        activationVariant.blob.cbSize = sizeof(params);
        activationVariant.blob.pBlobData =
            reinterpret_cast<BYTE*>(&params);

        IActivateAudioInterfaceAsyncOperation* operation = nullptr;
        HRESULT result = ActivateAudioInterfaceAsync(
            kVirtualAudioDeviceProcessLoopback,
            IID_IAudioClient,
            &activationVariant,
            handler,
            &operation);
        if (SUCCEEDED(result))
        {
            const DWORD waitResult = WaitForSingleObject(
                handler->event_handle(),
                5000u);
            if (waitResult == WAIT_OBJECT_0)
            {
                result = handler->result();
                if (SUCCEEDED(result))
                {
                    *audioClient = handler->detach_audio_client();
                }
            }
            else
            {
                result = waitResult == WAIT_TIMEOUT
                    ? HRESULT_FROM_WIN32(ERROR_TIMEOUT)
                    : HRESULT_FROM_WIN32(GetLastError());
            }
        }
        release_com(operation);
        handler->Release();
        return result;
    }

    constexpr GUID kAudioSubtypePcm {
        0x00000001,
        0x0000,
        0x0010,
        { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
    };

    constexpr GUID kAudioSubtypeIeeeFloat {
        0x00000003,
        0x0000,
        0x0010,
        { 0x80, 0x00, 0x00, 0xaa, 0x00, 0x38, 0x9b, 0x71 }
    };

    bool is_float_mix_format(const WAVEFORMATEX& format)
    {
        if (format.wFormatTag == WAVE_FORMAT_IEEE_FLOAT)
        {
            return true;
        }
        if (format.wFormatTag != WAVE_FORMAT_EXTENSIBLE)
        {
            return false;
        }
        const auto& extensible =
            reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(format);
        return IsEqualGUID(extensible.SubFormat, kAudioSubtypeIeeeFloat);
    }

    bool is_pcm_mix_format(const WAVEFORMATEX& format)
    {
        if (format.wFormatTag == WAVE_FORMAT_PCM)
        {
            return true;
        }
        if (format.wFormatTag != WAVE_FORMAT_EXTENSIBLE)
        {
            return false;
        }
        const auto& extensible =
            reinterpret_cast<const WAVEFORMATEXTENSIBLE&>(format);
        return IsEqualGUID(extensible.SubFormat, kAudioSubtypePcm);
    }

    float read_pcm24_sample(const BYTE* bytes)
    {
        std::int32_t value =
            static_cast<std::int32_t>(bytes[0]) |
            (static_cast<std::int32_t>(bytes[1]) << 8) |
            (static_cast<std::int32_t>(bytes[2]) << 16);
        if ((value & 0x00800000) != 0)
        {
            value |= static_cast<std::int32_t>(0xFF000000u);
        }
        return static_cast<float>(value) / 8388608.0f;
    }
#endif
}

struct AudioLoopbackCapture::Impl
{
    Impl(
        AudioLoopbackCaptureCallbacks requestedCallbacks,
        AudioLoopbackCaptureOptions requestedOptions,
        AudioLoopbackPacketCallback packetCallback) :
        callbacks(std::move(requestedCallbacks)),
        onPacket(std::move(packetCallback)),
        mode(requestedOptions.mode),
#if defined(VIBRANCE_HAS_PULSE)
        target(std::make_shared<const UnixAudioCaptureTarget>(requestedOptions.targetProcessId, std::string{}))
#else
        targetProcessId(requestedOptions.targetProcessId)
#endif
    {
    }

    ~Impl()
    {
        stop();
#ifdef _WIN32
        if (captureChanged) CloseHandle(captureChanged);
#endif
    }

    bool start()
    {
        if (!AudioLoopbackCapture::platform_supported() ||
#ifdef _WIN32
            !captureChanged || (!callbacks.onSamples && !onPacket))
#else
            !callbacks.onSamples)
#endif
        {
            return false;
        }
        std::lock_guard lifecycleLock(lifecycleMutex);
        if (captureRequested)
        {
            return true;
        }
        if (captureThread.joinable())
        {
            captureThread.join();
        }
        captureRequested = true;
        try
        {
            captureThread = std::thread(&Impl::capture_loop, this);
        }
        catch (...)
        {
            captureRequested = false;
            return false;
        }
        return true;
    }

    void stop()
    {
        std::lock_guard lifecycleLock(lifecycleMutex);
        captureRequested = false;
#ifdef _WIN32
        signal_capture_change();
#endif
        if (captureThread.joinable())
        {
            if (captureThread.get_id() == std::this_thread::get_id())
            {
                return;
            }
            captureThread.join();
        }
    }

    bool publish_samples(
        std::span<const float> samples,
        float sampleRateHz)
    {
        try
        {
            callbacks.onSamples(samples, sampleRateHz);
            return true;
        }
        catch (...)
        {
            captureRequested = false;
            return false;
        }
    }

    void publish_reset() noexcept
    {
        if (!callbacks.onReset)
        {
            return;
        }
        try
        {
            callbacks.onReset();
        }
        catch (...)
        {
        }
    }

#ifdef _WIN32
    void signal_capture_change() const
    {
        if (captureChanged) SetEvent(captureChanged);
    }

    bool publish_packet(const BYTE* data, const AudioLoopbackFormat& format,
        UINT32 frames, DWORD flags)
    {
        bool discontinuity;
        {
            std::lock_guard lock(statusMutex);
            discontinuity = captureStatus.framesCaptured != 0u &&
                (flags & AUDCLNT_BUFFERFLAGS_DATA_DISCONTINUITY) != 0u;
            captureStatus.framesCaptured += frames;
            captureStatus.discontinuities += discontinuity;
        }
        if (onPacket)
        {
            const auto bytes = data && (flags & AUDCLNT_BUFFERFLAGS_SILENT) == 0u
                ? std::span(reinterpret_cast<const std::byte*>(data),
                    std::size_t(frames) * format.bytesPerFrame)
                : std::span<const std::byte> {};
            try
            {
                onPacket(bytes, format, frames, discontinuity);
            }
            catch (...)
            {
                captureRequested = false;
                return false;
            }
        }
        return true;
    }
#endif

    void capture_loop()
    {
#ifdef _WIN32
        HRESULT result = CoInitializeEx(nullptr, COINIT_MULTITHREADED);
        const bool ownsCom = SUCCEEDED(result);
        if (FAILED(result) && result != RPC_E_CHANGED_MODE)
        {
            publish_reset();
            captureRequested = false;
            return;
        }

        while (captureRequested)
        {
            const auto capturedMode = mode.load();
            const bool processOnly = capturedMode == AudioLoopbackCaptureMode::eProcessTree;
            const std::uint32_t capturedProcessId = processOnly
                ? targetProcessId.load()
                : 0u;
            if (processOnly && capturedProcessId == 0u)
            {
                WaitForSingleObject(captureChanged, INFINITE);
                continue;
            }

            IMMDeviceEnumerator* enumerator = nullptr;
            IMMDevice* device = nullptr;
            IAudioClient* audioClient = nullptr;
            IAudioCaptureClient* captureClient = nullptr;
            WAVEFORMATEX* allocatedMixFormat = nullptr;
            WAVEFORMATEX processFormat {};
            WAVEFORMATEX* mixFormat = nullptr;
            HANDLE audioReadyEvent = nullptr;
            bool started = false;


            SourceSessionVolume sourceVolume;
            float lastSourceVolume = 1.0f;
            if (callbacks.onSourceVolume) callbacks.onSourceVolume(lastSourceVolume);

            if (processOnly)
            {
                result = activate_process_audio_client(
                    capturedProcessId,
                    &audioClient);
                processFormat.wFormatTag = WAVE_FORMAT_IEEE_FLOAT;
                processFormat.nChannels = 2u;



                processFormat.nSamplesPerSec = 48000u;
                processFormat.wBitsPerSample = 32u;
                processFormat.nBlockAlign = static_cast<WORD>(
                    processFormat.nChannels *
                    processFormat.wBitsPerSample / 8u);
                processFormat.nAvgBytesPerSec =
                    processFormat.nSamplesPerSec *
                    processFormat.nBlockAlign;
                mixFormat = &processFormat;
            }
            else
            {
                result = CoCreateInstance(
                    CLSID_MMDeviceEnumerator,
                    nullptr,
                    CLSCTX_ALL,
                    IID_IMMDeviceEnumerator,
                    reinterpret_cast<void**>(&enumerator));
                if (SUCCEEDED(result))
                {
                    result = enumerator->GetDefaultAudioEndpoint(
                        eRender,
                        eConsole,
                        &device);
                }
                if (SUCCEEDED(result))
                {
                    result = device->Activate(
                        IID_IAudioClient,
                        CLSCTX_ALL,
                        nullptr,
                        reinterpret_cast<void**>(&audioClient));
                }
                if (SUCCEEDED(result))
                {
                    result = audioClient->GetMixFormat(&allocatedMixFormat);
                    mixFormat = allocatedMixFormat;
                }
            }

            if (SUCCEEDED(result) && mixFormat)
            {
                audioReadyEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
                if (!audioReadyEvent)
                {
                    result = HRESULT_FROM_WIN32(GetLastError());
                }
            }
            if (SUCCEEDED(result))
            {



                GUID captureSession {};
                result = CoCreateGuid(&captureSession);
                DWORD streamFlags = AUDCLNT_STREAMFLAGS_LOOPBACK |
                    AUDCLNT_STREAMFLAGS_EVENTCALLBACK;
                if (processOnly)
                {
                    streamFlags |= AUDCLNT_STREAMFLAGS_AUTOCONVERTPCM |
                        AUDCLNT_STREAMFLAGS_SRC_DEFAULT_QUALITY;
                }
                if (SUCCEEDED(result))
                {
                    result = audioClient->Initialize(
                        AUDCLNT_SHAREMODE_SHARED,
                        streamFlags,
                        0,
                        0,
                        mixFormat,
                        &captureSession);
                }
            }
            if (SUCCEEDED(result))
            {
                result = audioClient->SetEventHandle(audioReadyEvent);
            }
            if (SUCCEEDED(result))
            {
                result = audioClient->GetService(
                    IID_IAudioCaptureClient,
                    reinterpret_cast<void**>(&captureClient));
            }
            if (SUCCEEDED(result))
            {
                result = audioClient->Start();
                started = SUCCEEDED(result);
            }

            bool captureValid = SUCCEEDED(result);
            std::vector<float> monoSamples;
            const bool floatMix = mixFormat && is_float_mix_format(*mixFormat);
            const bool pcmMix = mixFormat && is_pcm_mix_format(*mixFormat);
            const auto format = captureValid && (floatMix || pcmMix)
                ? AudioLoopbackFormat { mixFormat->nSamplesPerSec, mixFormat->nChannels,
                    mixFormat->wBitsPerSample, mixFormat->nBlockAlign, floatMix }
                : AudioLoopbackFormat {};
            {
                std::lock_guard lock(statusMutex);
                captureStatus = { format };
                statusMode = capturedMode;
                statusTarget = capturedProcessId;
            }
            const float sampleRateHz = mixFormat
                ? static_cast<float>(std::max<DWORD>(
                    mixFormat->nSamplesPerSec,
                    1u))
                : 48000.0f;
            const HANDLE audioEvents[] { captureChanged, audioReadyEvent };
            while (captureRequested && mode.load() == capturedMode && captureValid &&
                (!processOnly ||
                    targetProcessId.load() == capturedProcessId))
            {
                const DWORD waitResult = WaitForMultipleObjects(ARRAYSIZE(audioEvents), audioEvents, FALSE, INFINITE);
                if (waitResult == WAIT_OBJECT_0)
                {
                    continue;
                }
                if (waitResult != WAIT_OBJECT_0 + 1u)
                {
                    captureValid = false;
                    break;
                }

                if (callbacks.onSourceVolume)
                {
                    const float volume = sourceVolume.read(capturedProcessId);
                    if (volume != lastSourceVolume)
                    {
                        callbacks.onSourceVolume(volume);
                        lastSourceVolume = volume;
                    }
                }
                while (captureRequested && mode.load() == capturedMode &&
                    (!processOnly ||
                        targetProcessId.load() == capturedProcessId))
                {
                    BYTE* data = nullptr;
                    UINT32 frameCount = 0u;
                    DWORD flags = 0u;
                    const HRESULT packetResult = captureClient->GetBuffer(
                            &data,
                            &frameCount,
                            &flags,
                            nullptr,
                            nullptr);
                    if (FAILED(packetResult))
                    {
                        captureValid = false;
                        break;
                    }
                    if (frameCount == 0u) break;

                    const bool silent = (flags & AUDCLNT_BUFFERFLAGS_SILENT) != 0u || !data;
                    captureValid = publish_packet(data, format, frameCount, flags);
                    if (!captureValid || !callbacks.onSamples)
                    {
                        captureValid = SUCCEEDED(captureClient->ReleaseBuffer(frameCount)) && captureValid;
                        if (!captureValid) break;
                        continue;
                    }

                    const std::uint16_t channels = std::max<std::uint16_t>(
                        mixFormat->nChannels,
                        1u);
                    monoSamples.assign(frameCount, 0.0f);
                    for (UINT32 frame = 0u; frame < frameCount; ++frame)
                    {
                        float& mono = monoSamples[frame];
                        if (!silent)
                        {
                            for (std::uint16_t channel = 0u;
                                 channel < channels;
                                 ++channel)
                            {
                                const std::size_t sampleIndex =
                                    static_cast<std::size_t>(frame) *
                                    channels + channel;
                                if (floatMix && mixFormat->wBitsPerSample == 32u)
                                {
                                    mono += reinterpret_cast<const float*>(
                                        data)[sampleIndex];
                                }
                                else if (pcmMix &&
                                    mixFormat->wBitsPerSample == 16u)
                                {
                                    mono += static_cast<float>(
                                        reinterpret_cast<const std::int16_t*>(
                                            data)[sampleIndex]) / 32768.0f;
                                }
                                else if (pcmMix &&
                                    mixFormat->wBitsPerSample == 24u)
                                {
                                    const BYTE* sampleBytes = data +
                                        static_cast<std::size_t>(frame) *
                                            mixFormat->nBlockAlign +
                                        channel * 3u;
                                    mono += read_pcm24_sample(sampleBytes);
                                }
                                else if (pcmMix &&
                                    mixFormat->wBitsPerSample == 32u)
                                {
                                    mono += static_cast<float>(
                                        reinterpret_cast<const std::int32_t*>(
                                            data)[sampleIndex]) /
                                        2147483648.0f;
                                }
                            }
                            mono /= static_cast<float>(channels);
                        }
                    }

                    if (captureRequested && mode.load() == capturedMode &&
                        (!processOnly || targetProcessId.load() == capturedProcessId))
                        captureValid = publish_samples(monoSamples, sampleRateHz);
                    captureValid = SUCCEEDED(captureClient->ReleaseBuffer(frameCount)) && captureValid;
                    if (!captureValid)
                    {
                        break;
                    }
                }
            }

            {
                std::lock_guard lock(statusMutex);
                captureStatus = {};
            }
            if (started)
            {
                audioClient->Stop();
            }
            if (allocatedMixFormat)
            {
                CoTaskMemFree(allocatedMixFormat);
            }
            release_com(captureClient);
            release_com(audioClient);
            release_com(device);
            release_com(enumerator);
            if (audioReadyEvent)
            {
                CloseHandle(audioReadyEvent);
            }




            if (captureRequested || processOnly)
            {
                publish_reset();
            }

            if (captureRequested && mode.load() == capturedMode &&
                (!processOnly ||
                    targetProcessId.load() == capturedProcessId))
            {
                WaitForSingleObject(captureChanged, 100u);
            }
        }

        if (ownsCom)
        {
            CoUninitialize();
        }
#elif defined(__APPLE__)
        mac_audio_capture_loop(callbacks, mode, targetProcessId, captureRequested);
#elif defined(VIBRANCE_HAS_PULSE)
        unix_audio_capture_loop(callbacks, mode, target, captureRequested);
#endif
    }

    AudioLoopbackCaptureCallbacks callbacks;
    AudioLoopbackPacketCallback onPacket;
#ifdef _WIN32
    const HANDLE captureChanged = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    mutable std::mutex statusMutex;
    AudioLoopbackCaptureStatus captureStatus;
    AudioLoopbackCaptureMode statusMode = AudioLoopbackCaptureMode::eSystemOutput;
    std::uint32_t statusTarget = 0u;
#endif
    std::atomic<AudioLoopbackCaptureMode> mode;
#if defined(VIBRANCE_HAS_PULSE)
    std::atomic<std::shared_ptr<const UnixAudioCaptureTarget>> target;
#else
    std::atomic<std::uint32_t> targetProcessId { 0u };
#endif
    std::atomic_bool captureRequested { false };
    std::mutex lifecycleMutex;
    std::thread captureThread;
};

AudioLoopbackCapture::AudioLoopbackCapture(
    AudioSpectrumProcessor& processor,
    AudioLoopbackCaptureOptions options) :
    AudioLoopbackCapture(
        AudioLoopbackCaptureCallbacks {
            [&processor](std::span<const float> samples, float sampleRateHz) {
                if (processor.sample_rate() != sampleRateHz)
                {
                    processor.set_sample_rate(sampleRateHz);
                }
                processor.push_samples(samples);
            },
            [&processor]() {
                processor.reset();
            },
            [&processor](float volume) {
                processor.set_source_volume(volume);
            }
        },
        options)
{
}

AudioLoopbackCapture::AudioLoopbackCapture(
    AudioLoopbackCaptureCallbacks callbacks,
    AudioLoopbackCaptureOptions options) :
    AudioLoopbackCapture(std::move(callbacks), options, {})
{
}

AudioLoopbackCapture::AudioLoopbackCapture(AudioLoopbackCaptureCallbacks callbacks,
    AudioLoopbackCaptureOptions options, AudioLoopbackPacketCallback onPacket) :
    impl(std::make_unique<Impl>(std::move(callbacks), options, std::move(onPacket)))
{
}

AudioLoopbackCapture::~AudioLoopbackCapture() = default;

bool AudioLoopbackCapture::platform_supported()
{
#ifdef _WIN32
    return true;
#elif defined(__APPLE__)
    return mac_audio_capture_supported();
#elif defined(VIBRANCE_HAS_PULSE)
    return true;
#else
    return false;
#endif
}

bool AudioLoopbackCapture::start()
{
    return impl->start();
}

void AudioLoopbackCapture::stop()
{
    impl->stop();
}

bool AudioLoopbackCapture::running() const
{
    return impl->captureRequested.load();
}

AudioLoopbackCaptureStatus AudioLoopbackCapture::status() const
{
#ifdef _WIN32
    std::lock_guard lock(impl->statusMutex);
    if (running() && impl->statusMode == impl->mode.load() &&
        (!captures_process_tree() || impl->statusTarget == target_process_id()))
        return impl->captureStatus;
#endif
    return {};
}

bool AudioLoopbackCapture::captures_process_tree() const
{
    return impl->mode.load() == AudioLoopbackCaptureMode::eProcessTree;
}

bool AudioLoopbackCapture::set_mode(AudioLoopbackCaptureMode mode)
{
    const bool changed = impl->mode.exchange(mode) != mode;
#ifdef _WIN32
    if (changed) impl->signal_capture_change();
#endif
    return changed;
}

std::uint32_t AudioLoopbackCapture::target_process_id() const
{
#if defined(VIBRANCE_HAS_PULSE)
    return impl->target.load()->processId;
#else
    return impl->targetProcessId.load();
#endif
}

bool AudioLoopbackCapture::set_target_process_id(std::uint32_t processId)
{
    return set_target_process_id(processId, {});
}

bool AudioLoopbackCapture::set_target_process_id(std::uint32_t processId, [[maybe_unused]] std::string_view application)
{
    if (!captures_process_tree())
    {
        return false;
    }
#if defined(VIBRANCE_HAS_PULSE)
    const auto current = impl->target.load();
    if (current->processId == processId && current->application == application) return false;
    impl->target.store(std::make_shared<const UnixAudioCaptureTarget>(processId, std::string(application)));
    return true;
#else
    const bool changed = impl->targetProcessId.exchange(processId) != processId;
#ifdef _WIN32
    if (changed) impl->signal_capture_change();
#endif
    return changed;
#endif
}
