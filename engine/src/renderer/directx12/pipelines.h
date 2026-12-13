// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#pragma once

#include "device.h"
#include <atomic>
#include <mutex>

namespace vibrance::renderer::directx12
{
class Pipelines final
{
public:
    explicit Pipelines(ComPtr<ID3D12Device> adapterDevice);
    ID3D12PipelineState* compute(PipelineType type);
    ID3D12PipelineState* model(uint32_t samples);
    ID3D12PipelineState* blit(DXGI_FORMAT format);
    ID3D12CommandQueue* command_queue();
    bool window_prepared() const noexcept;
    void prepare_window();

    const ComPtr<ID3D12Device> device;
    ComPtr<ID3D12RootSignature> computeRoot, modelRoot, blitRoot;

private:
    struct Pipeline
    {
        std::once_flag initialisation;
        ComPtr<ID3D12PipelineState> state;
    };

    std::array<Pipeline, static_cast<size_t>(PipelineType::eTextMSDFBatch) + 1u> computePipelines;
    std::array<Pipeline, 5> modelPipelines;
    std::array<Pipeline, 2> blitPipelines;
    std::once_flag modelRootInitialisation, blitRootInitialisation;
    std::once_flag queueInitialisation;
    ComPtr<ID3D12CommandQueue> queue;
    std::atomic<bool> windowPrepared = false;
};

std::shared_ptr<Pipelines> adapter_pipelines(const ComPtr<ID3D12Device>& device);
}
