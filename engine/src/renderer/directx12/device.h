// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include <vibranceUI/renderer/common/render_types.h>
#include <array>
#include <future>
#include <memory>
#include <span>
#include <unordered_map>
#include <vector>

#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <d3d12.h>
#include <d3d12sdklayers.h>
#include <dxgi1_6.h>
#include <wrl/client.h>

namespace vibrance::renderer::directx12
{
using Microsoft::WRL::ComPtr;
constexpr DXGI_FORMAT colourFormat = DXGI_FORMAT_R8G8B8A8_UNORM;
constexpr DXGI_FORMAT depthFormat = DXGI_FORMAT_D32_FLOAT;
constexpr uint32_t textCapacity = 4096u;
constexpr uint32_t frameCount = 3u;

void check(HRESULT result, const char* operation);

struct Texture
{
    ComPtr<ID3D12Resource> resource;
    D3D12_RESOURCE_STATES state = D3D12_RESOURCE_STATE_COMMON;
};

struct ComputeViews
{
    Texture* depth = nullptr;
    Texture* colour = nullptr;
    Texture* temporary = nullptr;
    Texture* hosted = nullptr;
    Texture* blur = nullptr;
    Texture* font = nullptr;
    Texture* cached = nullptr;
    Texture* backdrop = nullptr;
    Texture* output = nullptr;
    Texture* mediaBlur = nullptr;
    Texture* media = nullptr;
    bool textBatch = false;
};

struct Sampler
{
    uint32_t minFilter = 9987u, magFilter = 9729u, wrapS = 10497u, wrapT = 10497u;
    bool operator==(const Sampler&) const = default;
};

class Pipelines;

class Device
{
public:
    ~Device();
    void initialise(HWND window, uint32_t samples);
    std::future<void> prepare_window_pipelines() const;
    void prepare_model_pipeline();
    bool begin(bool block);
    uint64_t submit();
    uint64_t signal();
    void abandon() noexcept;
    void wait(uint64_t value);
    void drain();
    void release_completed_resources();
    void log_diagnostics() const noexcept;
    bool complete(uint64_t value) const;

    Texture texture(uint32_t width, uint32_t height, DXGI_FORMAT format,
        D3D12_RESOURCE_FLAGS flags, D3D12_RESOURCE_STATES state, uint32_t samples = 1u,
        uint16_t mipLevels = 1u, D3D12_HEAP_FLAGS heapFlags = D3D12_HEAP_FLAG_NONE) const;
    ComPtr<ID3D12Resource> buffer(uint64_t size, D3D12_HEAP_TYPE heap, D3D12_RESOURCE_STATES state) const;
    Texture upload_texture(uint32_t width, uint32_t height, std::span<const unsigned char> rgba,
        bool srgb, bool mipmaps, bool storage = false);
    ComPtr<ID3D12Resource> upload_vertices(std::span<const std::byte> vertices);
    void transition(Texture& texture, D3D12_RESOURCE_STATES state);
    void barrier();
    void dispatch(PipelineType pipeline, const ComputeViews& views, const void* constants,
        uint32_t bytes, uint32_t width, uint32_t height, uint32_t layers);
    template<class Constants>
    void dispatch(PipelineType pipeline, const ComputeViews& views, const Constants& constants,
        uint32_t width, uint32_t height, uint32_t layers = 1u)
    {
        static_assert(sizeof(Constants) % 4u == 0 && sizeof(Constants) <= 128);
        dispatch(pipeline, views, &constants, sizeof(constants), width, height, layers);
    }
    uint32_t write_glyphs(std::span<const Renderer2DPushConstants> glyphs);
    void blit(Texture& source, Texture& target);
    void begin_model(Texture& colour, Texture& depth, glm::vec4 viewport, glm::uvec4 scissor);
    void draw_model(const D3D12_VERTEX_BUFFER_VIEW& vertices, const Model3DPushConstants& constants,
        const std::array<Texture*, 5>& textures, const std::array<Sampler, 5>& samplers,
        uint32_t first, uint32_t count);

    ComPtr<IDXGIFactory4> factory;
    ComPtr<ID3D12Device> device;
    ComPtr<ID3D12CommandQueue> queue;
    ComPtr<ID3D12GraphicsCommandList> commands;
    bool tearing = false;
    uint32_t samples = 1u;

private:
    using ViewKey = std::array<ID3D12Resource*, 13>;
    struct ViewHash { std::size_t operator()(const ViewKey& value) const noexcept; };
    struct Frame
    {
        ComPtr<ID3D12CommandAllocator> allocator;
        ComPtr<ID3D12DescriptorHeap> views, samplers;
        std::vector<ComPtr<ID3D12DescriptorHeap>> previousViews;
        ComPtr<ID3D12Resource> glyphConstants;
        std::byte* glyphData = nullptr;
        std::vector<ComPtr<ID3D12Resource>> retained;
        std::unordered_map<ViewKey, uint32_t, ViewHash> computeTables;
        std::vector<std::pair<std::array<Sampler, 5>, uint32_t>> samplerTables;
        uint32_t nextView = 0u, nextSampler = 0u, glyphs = 0u;
        uint32_t viewCapacity = 0u;
        uint64_t fence = 0u;
    };

    void bind_draw_heaps(bool withSamplers);
    uint32_t allocate_views(uint32_t count);
    D3D12_CPU_DESCRIPTOR_HANDLE cpu_view(uint32_t index) const;
    D3D12_GPU_DESCRIPTOR_HANDLE gpu_view(uint32_t index) const;
    D3D12_GPU_DESCRIPTOR_HANDLE sampler_table(const std::array<Sampler, 5>& samplers);
    uint32_t compute_table(const ComputeViews& views);
    void srv(uint32_t index, const Texture* texture) const;

    std::array<Frame, frameCount> frames;
    Frame* frame = nullptr;
    bool heapsBound = false;
    uint32_t nextFrame = 0u, viewStep = 0u, samplerStep = 0u;
    ComPtr<ID3D12Fence> fence;
    ComPtr<ID3D12InfoQueue> diagnostics;
    HANDLE fenceEvent = nullptr;
    uint64_t lastFence = 0u;
    ComPtr<ID3D12DescriptorHeap> rtv, dsv;
    std::shared_ptr<Pipelines> pipelines;
};
}
