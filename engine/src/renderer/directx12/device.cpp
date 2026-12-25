// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "device.h"
#include "pipelines.h"
#include <vibranceUI/core/logger.h>
#include <vibranceUI/core/path_utf8.h>
#include <algorithm>
#include <bit>
#include <cmath>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <mutex>
#include <sstream>
#include <stdexcept>
#include <string>
#include <system_error>

namespace vibrance::renderer::directx12
{
namespace
{
constexpr uint32_t viewCount = 32768u;
constexpr uint32_t initialViewCount = 1024u;
constexpr uint32_t samplerCount = D3D12_MAX_SHADER_VISIBLE_SAMPLER_HEAP_SIZE;
constexpr auto shaderRead = D3D12_RESOURCE_STATE_NON_PIXEL_SHADER_RESOURCE | D3D12_RESOURCE_STATE_PIXEL_SHADER_RESOURCE;
constexpr auto unordered = D3D12_RESOURCE_STATE_UNORDERED_ACCESS;

constexpr auto linearChannels = [] {
    std::array<float, 256> channels {};
    for (size_t i = 0; i < channels.size(); ++i)
        channels[i] = static_cast<float>(i) / 255.0f;
    return channels;
}();

const std::array<float, 256>& srgb_channels()
{
    static const auto channels = [] {
        auto values = linearChannels;
        for (auto& value : values)
            value = value <= 0.04045f ? value / 12.92f : std::pow((value + 0.055f) / 1.055f, 2.4f);
        return values;
    }();
    return channels;
}

void downsample_rgba(const unsigned char* source, const D3D12_SUBRESOURCE_FOOTPRINT& previous,
    unsigned char* destination, const D3D12_SUBRESOURCE_FOOTPRINT& next, bool srgb)
{
    const auto& colourChannels = srgb ? srgb_channels() : linearChannels;
    for (uint32_t y = 0; y < next.Height; ++y)
    {
        const uint32_t top = y * previous.Height / next.Height;
        const uint32_t bottom = (y + 1u) * previous.Height / next.Height;
        for (uint32_t x = 0; x < next.Width; ++x)
        {
            const uint32_t left = x * previous.Width / next.Width;
            const uint32_t right = (x + 1u) * previous.Width / next.Width;
            const float count = static_cast<float>((right - left) * (bottom - top));
            std::array<float, 4> sums {};
            for (uint32_t sy = top; sy < bottom; ++sy)
            {
                const auto* pixel = source + (static_cast<size_t>(sy) * previous.Width + left) * 4u;
                for (uint32_t sx = left; sx < right; ++sx, pixel += 4u)
                {
                    sums[0] += colourChannels[pixel[0]];
                    sums[1] += colourChannels[pixel[1]];
                    sums[2] += colourChannels[pixel[2]];
                    sums[3] += linearChannels[pixel[3]];
                }
            }

            for (uint32_t c = 0; c < sums.size(); ++c)
            {
                float value = sums[c] / count;
                if (srgb && c != 3u)
                    value = value <= 0.0031308f ? value * 12.92f : 1.055f * std::pow(value, 1.0f / 2.4f) - 0.055f;
                *destination++ = static_cast<unsigned char>(std::lround(std::clamp(value, 0.0f, 1.0f) * 255.0f));
            }
        }
    }
}

ComPtr<ID3D12DescriptorHeap> make_heap(ID3D12Device* device, D3D12_DESCRIPTOR_HEAP_TYPE type,
    uint32_t count, bool visible)
{
    D3D12_DESCRIPTOR_HEAP_DESC description { type, count,
        visible ? D3D12_DESCRIPTOR_HEAP_FLAG_SHADER_VISIBLE : D3D12_DESCRIPTOR_HEAP_FLAG_NONE, 0u };
    ComPtr<ID3D12DescriptorHeap> heap;
    check(device->CreateDescriptorHeap(&description, IID_PPV_ARGS(heap.GetAddressOf())),
        "Create DirectX 12 descriptor heap");
    return heap;
}

std::string failure_message(HRESULT result, const char* operation)
{
    std::ostringstream message;
    message << operation << " failed (HRESULT 0x" << std::hex << static_cast<uint32_t>(result) << ").";
    return message.str();
}

std::string device_for(IDXGIAdapter* adapter, ComPtr<ID3D12Device>& device)
{
    ComPtr<ID3D12Device> candidate;
    const auto created = D3D12CreateDevice(adapter, D3D_FEATURE_LEVEL_11_0, IID_PPV_ARGS(candidate.GetAddressOf()));
    if (FAILED(created)) return failure_message(created, "Create DirectX 12 device");
    D3D12_FEATURE_DATA_SHADER_MODEL model { D3D_SHADER_MODEL_6_0 };
    const auto shaderSupport = candidate->CheckFeatureSupport(D3D12_FEATURE_SHADER_MODEL, &model, sizeof(model));
    if (FAILED(shaderSupport)) return failure_message(shaderSupport, "Query DirectX 12 shader model");
    if (model.HighestShaderModel < D3D_SHADER_MODEL_6_0) return "The device does not support Shader Model 6.0.";
    for (DXGI_FORMAT format : { colourFormat, DXGI_FORMAT_R16G16B16A16_FLOAT })
    {
        D3D12_FEATURE_DATA_FORMAT_SUPPORT support { format, {}, {} };
        const auto required = D3D12_FORMAT_SUPPORT2_UAV_TYPED_LOAD | D3D12_FORMAT_SUPPORT2_UAV_TYPED_STORE;
        const auto formatSupport = candidate->CheckFeatureSupport(D3D12_FEATURE_FORMAT_SUPPORT, &support, sizeof(support));
        if (FAILED(formatSupport)) return failure_message(formatSupport, "Query DirectX 12 texture format");
        if ((support.Support2 & required) != required)
            return "The device does not support typed UAV loads and stores for DXGI format " +
                std::to_string(format) + ".";
    }
    device = std::move(candidate);
    return {};
}

D3D12_TEXTURE_ADDRESS_MODE address_mode(uint32_t mode)
{
    switch (mode)
    {
    case 33071u: return D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    case 33648u: return D3D12_TEXTURE_ADDRESS_MODE_MIRROR;
    default: return D3D12_TEXTURE_ADDRESS_MODE_WRAP;
    }
}

D3D12_SAMPLER_DESC sampler_description(const Sampler& source)
{
    const auto min = source.minFilter == 9728u || source.minFilter == 9984u || source.minFilter == 9986u ?
        D3D12_FILTER_TYPE_POINT : D3D12_FILTER_TYPE_LINEAR;
    const auto mag = source.magFilter == 9728u ? D3D12_FILTER_TYPE_POINT : D3D12_FILTER_TYPE_LINEAR;
    const auto mip = source.minFilter >= 9986u ? D3D12_FILTER_TYPE_LINEAR : D3D12_FILTER_TYPE_POINT;
    D3D12_SAMPLER_DESC sampler {};
    sampler.Filter = D3D12_ENCODE_BASIC_FILTER(min, mag, mip, D3D12_FILTER_REDUCTION_TYPE_STANDARD);
    sampler.AddressU = address_mode(source.wrapS);
    sampler.AddressV = address_mode(source.wrapT);
    sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxAnisotropy = 1u;
    sampler.MaxLOD = source.minFilter < 9984u ? 0.0f : D3D12_FLOAT32_MAX;
    return sampler;
}
}

void check(HRESULT result, const char* operation)
{
    if (FAILED(result)) throw std::runtime_error(failure_message(result, operation));
}

Device::~Device()
{
    try { drain(); } catch (...) {}
    log_diagnostics();
    for (auto& pending : frames)
        if (pending.glyphData) pending.glyphConstants->Unmap(0u, nullptr);
    if (fenceEvent) CloseHandle(fenceEvent);
}

void Device::initialise(HWND window, uint32_t requestedSamples)
{
    const char* debug = std::getenv("VIBRANCE_D3D12_DEBUG");
    const bool debugging = debug && std::string_view(debug) == "1";
    static std::once_flag debugConfiguration;
    std::call_once(debugConfiguration, [debugging] {
        if (!debugging) return;
        ComPtr<ID3D12Debug> layer;
        if (SUCCEEDED(D3D12GetDebugInterface(IID_PPV_ARGS(layer.GetAddressOf())))) layer->EnableDebugLayer();
    });
    const LogOperation initialisation("DirectX 12 device initialisation");
    check(CreateDXGIFactory2(0u, IID_PPV_ARGS(factory.GetAddressOf())), "Create DXGI factory");
    std::vector<ComPtr<IDXGIAdapter1>> candidates;
    const HMONITOR monitor = MonitorFromWindow(window, MONITOR_DEFAULTTONEAREST);
    for (uint32_t index = 0u;; ++index)
    {
        ComPtr<IDXGIAdapter1> candidate;
        if (factory->EnumAdapters1(index, candidate.GetAddressOf()) != S_OK) break;
        DXGI_ADAPTER_DESC1 description {};
        if (FAILED(candidate->GetDesc1(&description)) || (description.Flags & DXGI_ADAPTER_FLAG_SOFTWARE)) continue;
        bool drivesWindow = false;
        for (uint32_t outputIndex = 0u;; ++outputIndex)
        {
            ComPtr<IDXGIOutput> output;
            if (candidate->EnumOutputs(outputIndex, output.GetAddressOf()) != S_OK) break;
            DXGI_OUTPUT_DESC props {};
            if (SUCCEEDED(output->GetDesc(&props)) && props.Monitor == monitor)
            {
                drivesWindow = true;
                break;
            }
        }
        if (drivesWindow) candidates.insert(candidates.begin(), std::move(candidate));
        else candidates.push_back(std::move(candidate));
    }
    std::string adapterErrors;
    for (const auto& adapter : candidates)
    {
        const auto error = device_for(adapter.Get(), device);
        if (device) break;
        DXGI_ADAPTER_DESC1 description {};
        const auto name = SUCCEEDED(adapter->GetDesc1(&description)) ?
            vibrance::path_utf8(std::filesystem::path(description.Description)) : "Graphics adapter";
        if (!adapterErrors.empty()) adapterErrors += '\n';
        adapterErrors += name + " - " + error;
    }
    if (!device && !candidates.empty())
        throw std::runtime_error(adapterErrors);
    if (candidates.empty())
    {
        ComPtr<IDXGIAdapter1> warp;
        check(factory->EnumWarpAdapter(IID_PPV_ARGS(warp.GetAddressOf())), "Find DirectX 12 WARP adapter");
        if (const auto error = device_for(warp.Get(), device); !device)
            throw std::runtime_error("DirectX 12 WARP - " + error);
    }
    if (debugging) device.As(&diagnostics);
    ComPtr<IDXGIFactory5> factory5;
    BOOL allowTearing = FALSE;
    tearing = SUCCEEDED(factory.As(&factory5)) &&
        SUCCEEDED(factory5->CheckFeatureSupport(DXGI_FEATURE_PRESENT_ALLOW_TEARING, &allowTearing, sizeof(allowTearing))) &&
        allowTearing;
    for (uint32_t candidate : { 16u, 8u, 4u, 2u })
    {
        if (candidate > requestedSamples) continue;
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS colour { colourFormat, candidate, {}, 0u };
        D3D12_FEATURE_DATA_MULTISAMPLE_QUALITY_LEVELS depth { depthFormat, candidate, {}, 0u };
        if (SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &colour, sizeof(colour))) &&
            SUCCEEDED(device->CheckFeatureSupport(D3D12_FEATURE_MULTISAMPLE_QUALITY_LEVELS, &depth, sizeof(depth))) &&
            colour.NumQualityLevels && depth.NumQualityLevels)
        {
            samples = candidate;
            break;
        }
    }
    pipelines = adapter_pipelines(device);
    queue = pipelines->command_queue();
    check(device->CreateFence(0u, {}, IID_PPV_ARGS(fence.GetAddressOf())), "Create DirectX 12 fence");
    fenceEvent = CreateEventW(nullptr, FALSE, FALSE, nullptr);
    if (!fenceEvent) check(HRESULT_FROM_WIN32(GetLastError()), "Create DirectX 12 fence event");
    viewStep = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV);
    samplerStep = device->GetDescriptorHandleIncrementSize(D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER);
}

std::future<void> Device::prepare_window_pipelines() const
{
    if (pipelines->window_prepared()) return {};
    try
    {
        return std::async(std::launch::async, [shared = pipelines] { shared->prepare_window(); });
    }
    catch (const std::system_error&)
    {
        pipelines->prepare_window();
        return {};
    }
}

void Device::prepare_model_pipeline()
{
    pipelines->model(samples);
    pipelines->compute(PipelineType::eCompositeHosted3D);
}

bool Device::complete(uint64_t value) const
{
    if (!value) return true;
    const uint64_t completed = fence->GetCompletedValue();
    if (completed == UINT64_MAX) check(device->GetDeviceRemovedReason(), "DirectX 12 device");
    return completed >= value;
}

void Device::wait(uint64_t value)
{
    if (complete(value)) return;
    check(fence->SetEventOnCompletion(value, fenceEvent), "Set DirectX 12 fence event");
    if (WaitForSingleObject(fenceEvent, INFINITE) != WAIT_OBJECT_0)
        check(HRESULT_FROM_WIN32(GetLastError()), "Wait for a DirectX 12 fence");
    (void)complete(value);
}

void Device::drain()
{
    if (fence)
    {
        wait(lastFence);
        release_completed_resources();
    }
}

void Device::release_completed_resources()
{
    if (!std::ranges::any_of(frames, [this](const auto& submitted) {
            return &submitted != frame && (!submitted.retained.empty() || !submitted.previousViews.empty());
        })) return;
    const auto completed = fence->GetCompletedValue();
    if (completed == UINT64_MAX) check(device->GetDeviceRemovedReason(), "DirectX 12 device");
    for (auto& submitted : frames)
    {
        if (&submitted == frame || submitted.fence > completed) continue;
        submitted.retained.clear();
        submitted.previousViews.clear();
    }
}

void Device::log_diagnostics() const noexcept
{
    if (!diagnostics) return;
    try
    {
        const auto count = diagnostics->GetNumStoredMessagesAllowedByRetrievalFilter();
        std::vector<std::byte> storage;
        for (uint64_t index = 0; index < count; ++index)
        {
            SIZE_T size = 0;
            if (FAILED(diagnostics->GetMessage(index, nullptr, &size))) continue;
            storage.resize(size);
            auto* message = reinterpret_cast<D3D12_MESSAGE*>(storage.data());
            if (SUCCEEDED(diagnostics->GetMessage(index, message, &size)) &&
                message->Severity <= D3D12_MESSAGE_SEVERITY_ERROR)
                Logger::fetch_logger()->error(std::string("D3D12 debug layer: ") + message->pDescription);
        }
        diagnostics->ClearStoredMessages();
    }
    catch (...) {}
}

bool Device::begin(bool block)
{
    log_diagnostics();
    auto& pending = frames[nextFrame];
    if (block) wait(pending.fence);
    else if (!complete(pending.fence)) return false;
    if (pending.allocator)
        check(pending.allocator->Reset(), "Reset DirectX 12 command allocator");
    else
        check(device->CreateCommandAllocator(D3D12_COMMAND_LIST_TYPE_DIRECT,
            IID_PPV_ARGS(pending.allocator.GetAddressOf())), "Create DirectX 12 command allocator");
    if (commands)
        check(commands->Reset(pending.allocator.Get(), nullptr), "Reset DirectX 12 command list");
    else
        check(device->CreateCommandList(0u, D3D12_COMMAND_LIST_TYPE_DIRECT, pending.allocator.Get(), nullptr,
            IID_PPV_ARGS(commands.GetAddressOf())), "Create DirectX 12 command list");
    frame = &pending;
    pending.previousViews.clear();
    pending.retained.clear();
    pending.computeTables.clear();
    pending.samplerTables.clear();
    pending.nextView = pending.nextSampler = pending.glyphs = 0u;
    heapsBound = false;
    return true;
}

uint64_t Device::submit()
{
    check(commands->Close(), "Close DirectX 12 command list");
    ID3D12CommandList* lists[] { commands.Get() };
    queue->ExecuteCommandLists(1u, lists);
    frame->fence = signal();
    frame = nullptr;
    nextFrame = (nextFrame + 1u) % frameCount;
    return lastFence;
}

uint64_t Device::signal()
{
    check(queue->Signal(fence.Get(), lastFence + 1u), "Signal DirectX 12 queue");
    return ++lastFence;
}

void Device::abandon() noexcept
{
    if (!frame) return;
    commands->Close();
    frame->retained.clear();
    frame = nullptr;
}

Texture Device::texture(uint32_t width, uint32_t height, DXGI_FORMAT format,
    D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state, uint32_t sampleCount, uint16_t mipLevels,
    D3D12_HEAP_FLAGS heapFlags) const
{
    D3D12_HEAP_PROPERTIES heap {};
    heap.Type = D3D12_HEAP_TYPE_DEFAULT;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC desc {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_TEXTURE2D;
    desc.Width = width;
    desc.Height = height;
    desc.DepthOrArraySize = 1u;
    desc.MipLevels = mipLevels;
    desc.Format = format;
    desc.SampleDesc.Count = sampleCount;
    desc.Flags = flags;
    Texture out;
    out.state = state;
    check(device->CreateCommittedResource(&heap, heapFlags, &desc, state, nullptr,
        IID_PPV_ARGS(out.resource.GetAddressOf())), "Create DirectX 12 texture");
    return out;
}

ComPtr<ID3D12Resource> Device::buffer(uint64_t size, D3D12_HEAP_TYPE type, D3D12_RESOURCE_STATES state) const
{
    D3D12_HEAP_PROPERTIES heap {};
    heap.Type = type;
    heap.CreationNodeMask = heap.VisibleNodeMask = 1u;
    D3D12_RESOURCE_DESC desc {};
    desc.Dimension = D3D12_RESOURCE_DIMENSION_BUFFER;
    desc.Width = size;
    desc.Height = desc.DepthOrArraySize = desc.MipLevels = desc.SampleDesc.Count = 1u;
    desc.Layout = D3D12_TEXTURE_LAYOUT_ROW_MAJOR;
    ComPtr<ID3D12Resource> out;
    check(device->CreateCommittedResource(&heap, D3D12_HEAP_FLAG_NONE, &desc, state, nullptr,
        IID_PPV_ARGS(out.GetAddressOf())), "Create DirectX 12 buffer");
    return out;
}

Texture Device::upload_texture(uint32_t width, uint32_t height, std::span<const unsigned char> rgba,
    bool srgb, bool mipmaps, bool storage)
{
    if (!width || !height || width > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION ||
        height > D3D12_REQ_TEXTURE2D_U_OR_V_DIMENSION || rgba.size() != static_cast<size_t>(width) * height * 4u)
        throw std::invalid_argument("Invalid DirectX 12 texture upload dimensions.");
    const uint16_t levels = mipmaps ? static_cast<uint16_t>(std::bit_width(std::max(width, height))) : 1u;
    auto out = texture(width, height, srgb ? DXGI_FORMAT_R8G8B8A8_UNORM_SRGB : colourFormat,
        storage ? D3D12_RESOURCE_FLAG_ALLOW_UNORDERED_ACCESS : D3D12_RESOURCE_FLAG_NONE,
        D3D12_RESOURCE_STATE_COPY_DEST, 1u, levels);
    const auto desc = out.resource->GetDesc();
    std::array<D3D12_PLACED_SUBRESOURCE_FOOTPRINT, D3D12_REQ_MIP_LEVELS> footprints {};
    uint64_t size = 0;
    device->GetCopyableFootprints(&desc, 0u, levels, 0u, footprints.data(), nullptr, nullptr, &size);
    std::array<std::unique_ptr<unsigned char[]>, 2> mipPixels;
    for (uint32_t level = 1u; level < std::min<uint32_t>(levels, 3u); ++level)
    {
        const auto& footprint = footprints[level].Footprint;
        const size_t byteCount = static_cast<size_t>(footprint.Width) * footprint.Height * 4u;
        mipPixels[level - 1u] = std::make_unique_for_overwrite<unsigned char[]>(byteCount);
    }

    auto staging = buffer(size, D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    const D3D12_RANGE noReads {};
    void* mapped = nullptr;
    check(staging->Map(0u, &noReads, &mapped), "Map DirectX 12 texture staging buffer");

    const auto* pixels = rgba.data();
    for (uint32_t level = 0u; level < levels; ++level)
    {
        const auto& footprint = footprints[level].Footprint;
        if (level)
        {
            auto* mip = mipPixels[(level - 1u) % mipPixels.size()].get();
            downsample_rgba(pixels, footprints[level - 1u].Footprint, mip, footprint, srgb);
            pixels = mip;
        }
        const auto rowBytes = static_cast<size_t>(footprint.Width) * 4u;
        auto* upload = static_cast<std::byte*>(mapped) + footprints[level].Offset;
        for (uint32_t row = 0u; row < footprint.Height; ++row)
            std::memcpy(upload + static_cast<size_t>(row) * footprint.RowPitch, pixels + row * rowBytes, rowBytes);
    }
    staging->Unmap(0u, nullptr);
    frame->retained.push_back(staging);
    frame->retained.push_back(out.resource);
    for (uint32_t level = 0u; level < levels; ++level)
    {
        D3D12_TEXTURE_COPY_LOCATION from {}, to {};
        from.pResource = staging.Get();
        from.Type = D3D12_TEXTURE_COPY_TYPE_PLACED_FOOTPRINT;
        from.PlacedFootprint = footprints[level];
        to.pResource = out.resource.Get();
        to.Type = D3D12_TEXTURE_COPY_TYPE_SUBRESOURCE_INDEX;
        to.SubresourceIndex = level;
        commands->CopyTextureRegion(&to, 0u, 0u, 0u, &from, nullptr);
    }
    transition(out, storage ? unordered : shaderRead);
    return out;
}

ComPtr<ID3D12Resource> Device::upload_vertices(std::span<const std::byte> vertices)
{
    auto upload = buffer(vertices.size(), D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
    auto destination = buffer(vertices.size(), D3D12_HEAP_TYPE_DEFAULT, D3D12_RESOURCE_STATE_COPY_DEST);
    void* bytes = nullptr;
    const D3D12_RANGE noReads {};
    check(upload->Map(0u, &noReads, &bytes), "Map DirectX 12 vertex upload buffer");
    std::memcpy(bytes, vertices.data(), vertices.size());
    upload->Unmap(0u, nullptr);
    frame->retained.push_back(upload);
    frame->retained.push_back(destination);
    commands->CopyBufferRegion(destination.Get(), 0u, upload.Get(), 0u, vertices.size());
    Texture state { destination, D3D12_RESOURCE_STATE_COPY_DEST };
    transition(state, D3D12_RESOURCE_STATE_VERTEX_AND_CONSTANT_BUFFER);
    return destination;
}

void Device::transition(Texture& texture, D3D12_RESOURCE_STATES state)
{
    if (texture.state == state) return;
    D3D12_RESOURCE_BARRIER transition {};
    transition.Type = D3D12_RESOURCE_BARRIER_TYPE_TRANSITION;
    transition.Transition = { texture.resource.Get(), D3D12_RESOURCE_BARRIER_ALL_SUBRESOURCES, texture.state, state };
    commands->ResourceBarrier(1u, &transition);
    texture.state = state;
}

void Device::barrier()
{
    D3D12_RESOURCE_BARRIER barrier {};
    barrier.Type = D3D12_RESOURCE_BARRIER_TYPE_UAV;
    commands->ResourceBarrier(1u, &barrier);
}

std::size_t Device::ViewHash::operator()(const ViewKey& value) const noexcept
{
    size_t hash = 0u;
    for (auto* resource : value) hash = hash * 31u + std::hash<ID3D12Resource*>{}(resource);
    return hash;
}

void Device::bind_draw_heaps(bool withSamplers)
{
    if (heapsBound && (!withSamplers || frame->samplers)) return;
    if (!frame->views)
    {
        frame->views = make_heap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, initialViewCount, true);
        frame->viewCapacity = initialViewCount;
    }
    if (withSamplers && !frame->samplers)
        frame->samplers = make_heap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_SAMPLER, samplerCount, true);
    ID3D12DescriptorHeap* heaps[] { frame->views.Get(), frame->samplers.Get() };
    commands->SetDescriptorHeaps(frame->samplers ? 2u : 1u, heaps);
    heapsBound = true;
}

uint32_t Device::allocate_views(uint32_t count)
{
    bind_draw_heaps(false);
    if (count > viewCount)
        throw std::runtime_error("DirectX 12 frame exceeded its descriptor capacity.");
    if (count > frame->viewCapacity - frame->nextView)
    {
        const auto capacity = std::clamp(frame->viewCapacity * 2u, count, viewCount);
        auto expanded = make_heap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_CBV_SRV_UAV, capacity, true);
        frame->previousViews.push_back(std::move(frame->views));
        frame->views = std::move(expanded);
        frame->viewCapacity = capacity;
        frame->nextView = 0u;
        frame->computeTables.clear();
        heapsBound = false;
        bind_draw_heaps(false);
    }
    const uint32_t first = frame->nextView;
    frame->nextView += count;
    return first;
}

D3D12_CPU_DESCRIPTOR_HANDLE Device::cpu_view(uint32_t index) const
{
    auto handle = frame->views->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(index) * viewStep;
    return handle;
}

D3D12_GPU_DESCRIPTOR_HANDLE Device::gpu_view(uint32_t index) const
{
    auto handle = frame->views->GetGPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<uint64_t>(index) * viewStep;
    return handle;
}

void Device::srv(uint32_t index, const Texture* texture) const
{
    auto* resource = texture ? texture->resource.Get() : nullptr;
    D3D12_SHADER_RESOURCE_VIEW_DESC view {};
    view.Format = resource ? resource->GetDesc().Format : colourFormat;
    view.ViewDimension = D3D12_SRV_DIMENSION_TEXTURE2D;
    view.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    view.Texture2D.MipLevels = resource ? resource->GetDesc().MipLevels : 1u;
    device->CreateShaderResourceView(resource, &view, cpu_view(index));
}

uint32_t Device::compute_table(const ComputeViews& views)
{
    const auto resource = [](const Texture* texture) { return texture ? texture->resource.Get() : nullptr; };
    const ViewKey key { resource(views.depth), resource(views.colour), resource(views.temporary),
        resource(views.hosted), resource(views.blur), resource(views.font), resource(views.cached), nullptr,
        resource(views.backdrop), resource(views.output), resource(views.mediaBlur), resource(views.media),
        views.textBatch ? frame->glyphConstants.Get() : nullptr };
    if (const auto existing = frame->computeTables.find(key); existing != frame->computeTables.end())
        return existing->second;
    const uint32_t first = allocate_views(static_cast<uint32_t>(key.size()));
    for (uint32_t index = 0u; index < 11u; ++index)
    {
        D3D12_UNORDERED_ACCESS_VIEW_DESC view {};
        view.Format = index == 0u ? DXGI_FORMAT_R32_UINT :
            index == 10u ? DXGI_FORMAT_R16G16B16A16_FLOAT : colourFormat;
        view.ViewDimension = D3D12_UAV_DIMENSION_TEXTURE2D;
        device->CreateUnorderedAccessView(key[index], nullptr, &view, cpu_view(first + index));
    }
    srv(first + 11u, views.media);
    D3D12_SHADER_RESOURCE_VIEW_DESC glyph {};
    glyph.Format = DXGI_FORMAT_R32_TYPELESS;
    glyph.ViewDimension = D3D12_SRV_DIMENSION_BUFFER;
    glyph.Shader4ComponentMapping = D3D12_DEFAULT_SHADER_4_COMPONENT_MAPPING;
    glyph.Buffer.NumElements = textCapacity * sizeof(Renderer2DPushConstants) / 4u;
    glyph.Buffer.Flags = D3D12_BUFFER_SRV_FLAG_RAW;
    device->CreateShaderResourceView(key[12], &glyph, cpu_view(first + 12u));
    frame->computeTables.emplace(key, first);
    return first;
}

void Device::dispatch(PipelineType pipeline, const ComputeViews& views, const void* constants,
    uint32_t bytes, uint32_t width, uint32_t height, uint32_t layers)
{
    if (!width || !height) return;
    commands->SetComputeRootSignature(pipelines->computeRoot.Get());
    commands->SetPipelineState(pipelines->compute(pipeline));
    commands->SetComputeRoot32BitConstants(0u, bytes / 4u, constants, 0u);
    commands->SetComputeRootDescriptorTable(1u, gpu_view(compute_table(views)));
    const glm::uvec3 groups { (width + 7u) / 8u, (height + 7u) / 8u, layers };
    commands->SetComputeRoot32BitConstants(2u, 3u, &groups, 0u);
    commands->Dispatch(groups.x, groups.y, groups.z);
}

uint32_t Device::write_glyphs(std::span<const Renderer2DPushConstants> glyphs)
{
    if (!frame->glyphData)
    {
        auto bufferUpload = buffer(sizeof(Renderer2DPushConstants) * textCapacity,
            D3D12_HEAP_TYPE_UPLOAD, D3D12_RESOURCE_STATE_GENERIC_READ);
        const D3D12_RANGE noReads {};
        void* data = nullptr;
        check(bufferUpload->Map(0u, &noReads, &data), "Map DirectX 12 glyph constants");
        frame->glyphData = static_cast<std::byte*>(data);
        frame->glyphConstants = std::move(bufferUpload);
    }
    const uint32_t first = frame->glyphs;
    std::memcpy(frame->glyphData + first * sizeof(Renderer2DPushConstants), glyphs.data(), glyphs.size_bytes());
    frame->glyphs += static_cast<uint32_t>(glyphs.size());
    return first;
}

void Device::blit(Texture& source, Texture& target)
{
    const auto original = source.resource->GetDesc();
    const auto description = target.resource->GetDesc();
    if (original.Width == description.Width && original.Height == description.Height &&
        original.Format == description.Format)
    {
        transition(source, D3D12_RESOURCE_STATE_COPY_SOURCE);
        transition(target, D3D12_RESOURCE_STATE_COPY_DEST);
        commands->CopyResource(target.resource.Get(), source.resource.Get());
        transition(source, unordered);
        return;
    }
    transition(source, shaderRead);
    transition(target, D3D12_RESOURCE_STATE_RENDER_TARGET);
    if (!rtv) rtv = make_heap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1u, false);
    const auto view = rtv->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(target.resource.Get(), nullptr, view);
    const D3D12_VIEWPORT viewport { 0.0f, 0.0f, static_cast<float>(description.Width),
        static_cast<float>(description.Height), 0.0f, 1.0f };
    const D3D12_RECT scissor { 0, 0, static_cast<LONG>(description.Width), static_cast<LONG>(description.Height) };
    commands->OMSetRenderTargets(1u, &view, FALSE, nullptr);
    commands->RSSetViewports(1u, &viewport);
    commands->RSSetScissorRects(1u, &scissor);
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto pipeline = pipelines->blit(description.Format);
    commands->SetGraphicsRootSignature(pipelines->blitRoot.Get());
    commands->SetPipelineState(pipeline);
    const uint32_t slot = allocate_views(1u);
    srv(slot, &source);
    commands->SetGraphicsRootDescriptorTable(0u, gpu_view(slot));
    commands->DrawInstanced(3u, 1u, 0u, 0u);
    transition(source, unordered);
}

void Device::begin_model(Texture& colour, Texture& depth, glm::vec4 bounds, glm::uvec4 clip)
{
    transition(colour, D3D12_RESOURCE_STATE_RENDER_TARGET);
    bind_draw_heaps(true);
    if (!rtv) rtv = make_heap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_RTV, 1u, false);
    if (!dsv) dsv = make_heap(device.Get(), D3D12_DESCRIPTOR_HEAP_TYPE_DSV, 1u, false);
    const auto colourView = rtv->GetCPUDescriptorHandleForHeapStart();
    const auto depthView = dsv->GetCPUDescriptorHandleForHeapStart();
    device->CreateRenderTargetView(colour.resource.Get(), nullptr, colourView);
    device->CreateDepthStencilView(depth.resource.Get(), nullptr, depthView);
    const D3D12_RECT scissor { static_cast<LONG>(clip.x), static_cast<LONG>(clip.y),
        static_cast<LONG>(clip.x + clip.z), static_cast<LONG>(clip.y + clip.w) };
    const D3D12_VIEWPORT viewport { bounds.x, bounds.y, bounds.z, bounds.w, 0.0f, 1.0f };
    constexpr float clear[4] {};
    commands->ClearRenderTargetView(colourView, clear, 1u, &scissor);
    commands->ClearDepthStencilView(depthView, D3D12_CLEAR_FLAG_DEPTH, 1.0f, 0u, 1u, &scissor);
    commands->OMSetRenderTargets(1u, &colourView, FALSE, &depthView);
    commands->RSSetViewports(1u, &viewport);
    commands->RSSetScissorRects(1u, &scissor);
    commands->IASetPrimitiveTopology(D3D_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
    const auto pipeline = pipelines->model(samples);
    commands->SetGraphicsRootSignature(pipelines->modelRoot.Get());
    commands->SetPipelineState(pipeline);
}

D3D12_GPU_DESCRIPTOR_HANDLE Device::sampler_table(const std::array<Sampler, 5>& settings)
{
    auto gpuHandle = frame->samplers->GetGPUDescriptorHandleForHeapStart();
    for (const auto& [previous, index] : frame->samplerTables)
    {
        if (previous != settings) continue;
        gpuHandle.ptr += static_cast<uint64_t>(index) * samplerStep;
        return gpuHandle;
    }
    if (settings.size() > samplerCount - frame->nextSampler)
        throw std::runtime_error("DirectX 12 frame exceeded its sampler capacity.");
    const uint32_t first = frame->nextSampler;
    auto handle = frame->samplers->GetCPUDescriptorHandleForHeapStart();
    handle.ptr += static_cast<SIZE_T>(first) * samplerStep;
    for (const auto& sampler : settings)
    {
        const auto desc = sampler_description(sampler);
        device->CreateSampler(&desc, handle);
        handle.ptr += samplerStep;
    }
    frame->nextSampler += static_cast<uint32_t>(settings.size());
    frame->samplerTables.emplace_back(settings, first);
    gpuHandle.ptr += static_cast<uint64_t>(first) * samplerStep;
    return gpuHandle;
}

void Device::draw_model(const D3D12_VERTEX_BUFFER_VIEW& vertices, const Model3DPushConstants& constants,
    const std::array<Texture*, 5>& textures, const std::array<Sampler, 5>& samplers,
    uint32_t first, uint32_t count)
{
    const auto index = allocate_views(static_cast<uint32_t>(textures.size()));
    for (uint32_t slot = 0u; slot < textures.size(); ++slot) srv(index + slot, textures[slot]);
    commands->SetGraphicsRoot32BitConstants(0u, sizeof(constants) / 4u, &constants, 0u);
    commands->SetGraphicsRootDescriptorTable(1u, gpu_view(index));
    commands->SetGraphicsRootDescriptorTable(2u, sampler_table(samplers));
    commands->IASetVertexBuffers(0u, 1u, &vertices);
    commands->DrawInstanced(count, 1u, first, 0u);
}
}
