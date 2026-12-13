// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

#include "pipelines.h"
#include "directx12_shaders.h"
#include <vibranceUI/factories/mesh_factory.h>
#include <vibranceUI/core/logger.h>
#include <algorithm>
#include <bit>
#include <stdexcept>
#include <string>

namespace vibrance::renderer::directx12
{
namespace
{
D3D12_ROOT_PARAMETER table(std::span<const D3D12_DESCRIPTOR_RANGE> ranges)
{
    D3D12_ROOT_PARAMETER parameter {};
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_DESCRIPTOR_TABLE;
    parameter.DescriptorTable = { static_cast<UINT>(ranges.size()), ranges.data() };
    return parameter;
}

D3D12_ROOT_PARAMETER root_constants()
{
    D3D12_ROOT_PARAMETER parameter {};
    parameter.ParameterType = D3D12_ROOT_PARAMETER_TYPE_32BIT_CONSTANTS;
    parameter.Constants.Num32BitValues = 32u;
    return parameter;
}

D3D12_STATIC_SAMPLER_DESC linear_clamp(uint32_t space)
{
    D3D12_STATIC_SAMPLER_DESC sampler {};
    sampler.Filter = D3D12_FILTER_MIN_MAG_MIP_LINEAR;
    sampler.AddressU = sampler.AddressV = sampler.AddressW = D3D12_TEXTURE_ADDRESS_MODE_CLAMP;
    sampler.ComparisonFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    sampler.MaxAnisotropy = 1u;
    sampler.MaxLOD = D3D12_FLOAT32_MAX;
    sampler.RegisterSpace = space;
    return sampler;
}

ComPtr<ID3D12RootSignature> root_signature(ID3D12Device* device,
    std::span<const D3D12_ROOT_PARAMETER> parameters,
    std::span<const D3D12_STATIC_SAMPLER_DESC> samplers = {},
    D3D12_ROOT_SIGNATURE_FLAGS flags = D3D12_ROOT_SIGNATURE_FLAG_NONE)
{
    const D3D12_ROOT_SIGNATURE_DESC description {
        static_cast<UINT>(parameters.size()), parameters.data(),
        static_cast<UINT>(samplers.size()), samplers.data(), flags };
    ComPtr<ID3DBlob> code, diagnostics;
    const auto result = D3D12SerializeRootSignature(&description, D3D_ROOT_SIGNATURE_VERSION_1,
        code.GetAddressOf(), diagnostics.GetAddressOf());
    if (FAILED(result) && diagnostics)
        throw std::runtime_error(static_cast<const char*>(diagnostics->GetBufferPointer()));
    check(result, "Serialise DirectX 12 root signature");
    ComPtr<ID3D12RootSignature> root;
    check(device->CreateRootSignature(0u, code->GetBufferPointer(), code->GetBufferSize(),
        IID_PPV_ARGS(root.GetAddressOf())), "Create DirectX 12 root signature");
    return root;
}

D3D12_SHADER_BYTECODE shader(std::string_view name)
{
    const auto bytes = vibrance_embedded_shader_dxil(name);
    if (bytes.empty()) throw std::runtime_error("Missing DirectX 12 shader " + std::string(name));
    return { bytes.data(), bytes.size() };
}

D3D12_GRAPHICS_PIPELINE_STATE_DESC graphics_pipeline(ID3D12RootSignature* root,
    std::string_view vertex, std::string_view pixel)
{
    D3D12_GRAPHICS_PIPELINE_STATE_DESC desc {};
    desc.pRootSignature = root;
    desc.VS = shader(vertex);
    desc.PS = shader(pixel);
    auto& blend = desc.BlendState.RenderTarget[0];
    blend.SrcBlend = blend.SrcBlendAlpha = D3D12_BLEND_ONE;
    blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_ZERO;
    blend.BlendOp = blend.BlendOpAlpha = D3D12_BLEND_OP_ADD;
    blend.LogicOp = D3D12_LOGIC_OP_NOOP;
    blend.RenderTargetWriteMask = D3D12_COLOR_WRITE_ENABLE_ALL;
    desc.SampleMask = UINT_MAX;
    desc.RasterizerState.FillMode = D3D12_FILL_MODE_SOLID;
    desc.RasterizerState.CullMode = D3D12_CULL_MODE_NONE;
    desc.RasterizerState.DepthClipEnable = TRUE;
    desc.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_ALWAYS;
    const D3D12_DEPTH_STENCILOP_DESC noStencil {
        D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_STENCIL_OP_KEEP, D3D12_COMPARISON_FUNC_ALWAYS };
    desc.DepthStencilState.FrontFace = desc.DepthStencilState.BackFace = noStencil;
    desc.PrimitiveTopologyType = D3D12_PRIMITIVE_TOPOLOGY_TYPE_TRIANGLE;
    desc.NumRenderTargets = 1u;
    desc.RTVFormats[0] = colourFormat;
    desc.SampleDesc.Count = 1u;
    return desc;
}

}
Pipelines::Pipelines(ComPtr<ID3D12Device> adapterDevice) : device(std::move(adapterDevice))
{
    constexpr auto uav = D3D12_DESCRIPTOR_RANGE_TYPE_UAV;
    constexpr auto read = D3D12_DESCRIPTOR_RANGE_TYPE_SRV;
    const std::array<D3D12_DESCRIPTOR_RANGE, 5> ranges {{
        { uav, 2u, 0u, 0u, 0u }, { uav, 8u, 0u, 1u, 2u }, { uav, 1u, 8u, 2u, 10u },
        { read, 1u, 0u, 1u, 11u }, { read, 1u, 0u, 2u, 12u } }};
    auto workgroups = root_constants();
    workgroups.Constants.ShaderRegister = 1u;
    workgroups.Constants.Num32BitValues = 3u;
    const std::array computeParams { root_constants(), table(ranges), workgroups };
    const auto mediaSampler = linear_clamp(1u);
    computeRoot = root_signature(device.Get(), computeParams, std::span(&mediaSampler, 1u));
}

ID3D12PipelineState* Pipelines::compute(PipelineType type)
{
    constexpr std::array shaders {
        std::pair { PipelineType::eClear, "clear_screen.comp" },
        std::pair { PipelineType::eShape2D, "shape_2d.comp" },
        std::pair { PipelineType::eShadow2D, "shadow_2d.comp" },
        std::pair { PipelineType::eBlur2D, "blur_2d.comp" },
        std::pair { PipelineType::eTextMSDF, "text_msdf.comp" },
        std::pair { PipelineType::eTextMSDFBatch, "text_msdf_batch.comp" },
        std::pair { PipelineType::eMedia2D, "media_2d.comp" },
        std::pair { PipelineType::eComposite2D, "composite_2d.comp" },
        std::pair { PipelineType::eCompositeHosted3D, "hosted_3d_composite.comp" } };
    auto& entry = computePipelines[static_cast<size_t>(type)];
    std::call_once(entry.initialisation, [&] {
        const auto shaderEntry = std::ranges::find(shaders, type, &decltype(shaders)::value_type::first);
        if (shaderEntry == shaders.end()) throw std::invalid_argument("Unknown DirectX 12 compute pipeline.");
        const auto* name = shaderEntry->second;
        const LogOperation compilation(std::string("DirectX 12 pipeline ") + name);
        D3D12_COMPUTE_PIPELINE_STATE_DESC description {};
        description.pRootSignature = computeRoot.Get();
        description.CS = shader(name);
        check(device->CreateComputePipelineState(&description, IID_PPV_ARGS(entry.state.GetAddressOf())), name);
    });
    return entry.state.Get();
}

ID3D12PipelineState* Pipelines::model(uint32_t samples)
{
    std::call_once(modelRootInitialisation, [&] {
        const D3D12_DESCRIPTOR_RANGE modelReads { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 5u, 0u, 0u, 0u };
        const D3D12_DESCRIPTOR_RANGE modelSamplers { D3D12_DESCRIPTOR_RANGE_TYPE_SAMPLER, 5u, 0u, 0u, 0u };
        const std::array modelParams { root_constants(), table(std::span(&modelReads, 1u)),
            table(std::span(&modelSamplers, 1u)) };
        modelRoot = root_signature(device.Get(), modelParams, {}, D3D12_ROOT_SIGNATURE_FLAG_ALLOW_INPUT_ASSEMBLER_INPUT_LAYOUT);
    });
    auto& entry = modelPipelines[std::countr_zero(samples)];
    std::call_once(entry.initialisation, [&] {
        const LogOperation compilation("DirectX 12 model pipeline");
        auto& result = entry.state;
        constexpr std::array input {
            D3D12_INPUT_ELEMENT_DESC { "TEXCOORD", 0u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, offsetof(Vertex, pos) },
            D3D12_INPUT_ELEMENT_DESC { "TEXCOORD", 1u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, offsetof(Vertex, color) },
            D3D12_INPUT_ELEMENT_DESC { "TEXCOORD", 2u, DXGI_FORMAT_R32G32B32_FLOAT, 0u, offsetof(Vertex, normal) },
            D3D12_INPUT_ELEMENT_DESC { "TEXCOORD", 3u, DXGI_FORMAT_R32G32_FLOAT, 0u, offsetof(Vertex, uv) },
            D3D12_INPUT_ELEMENT_DESC { "TEXCOORD", 4u, DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, offsetof(Vertex, tangent) },
            D3D12_INPUT_ELEMENT_DESC { "TEXCOORD", 5u, DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, offsetof(Vertex, material) },
            D3D12_INPUT_ELEMENT_DESC { "TEXCOORD", 6u, DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, offsetof(Vertex, material2) },
            D3D12_INPUT_ELEMENT_DESC { "TEXCOORD", 7u, DXGI_FORMAT_R32G32B32A32_FLOAT, 0u, offsetof(Vertex, material3) } };
        auto model = graphics_pipeline(modelRoot.Get(), "model_3d.vert", "model_3d.frag");
        model.InputLayout = { input.data(), static_cast<UINT>(input.size()) };
        model.DepthStencilState.DepthEnable = TRUE;
        model.DepthStencilState.DepthWriteMask = D3D12_DEPTH_WRITE_MASK_ALL;
        model.DepthStencilState.DepthFunc = D3D12_COMPARISON_FUNC_LESS_EQUAL;
        model.DSVFormat = depthFormat;
        model.SampleDesc.Count = samples;
        model.RasterizerState.MultisampleEnable = samples > 1u;
        auto& blend = model.BlendState.RenderTarget[0];
        blend.BlendEnable = TRUE;
        blend.SrcBlend = D3D12_BLEND_SRC_ALPHA;
        blend.DestBlend = blend.DestBlendAlpha = D3D12_BLEND_INV_SRC_ALPHA;
        check(device->CreateGraphicsPipelineState(&model, IID_PPV_ARGS(result.GetAddressOf())), "Create DirectX 12 model pipeline");
    });
    return entry.state.Get();
}

ID3D12PipelineState* Pipelines::blit(DXGI_FORMAT format)
{
    std::call_once(blitRootInitialisation, [&] {
        const D3D12_DESCRIPTOR_RANGE blitRead { D3D12_DESCRIPTOR_RANGE_TYPE_SRV, 1u, 0u, 0u, 0u };
        const auto blitParameter = table(std::span(&blitRead, 1u));
        const auto blitSampler = linear_clamp(0u);
        blitRoot = root_signature(device.Get(), std::span(&blitParameter, 1u), std::span(&blitSampler, 1u));
    });
    auto& entry = blitPipelines[format == DXGI_FORMAT_B8G8R8A8_UNORM ? 1u : 0u];
    std::call_once(entry.initialisation, [&] {
        const LogOperation compilation("DirectX 12 presentation pipeline");
        auto description = graphics_pipeline(blitRoot.Get(), "present.vert", "present.frag");
        description.RTVFormats[0] = format;
        check(device->CreateGraphicsPipelineState(&description, IID_PPV_ARGS(entry.state.GetAddressOf())),
            "Create DirectX 12 presentation pipeline");
    });
    return entry.state.Get();
}

bool Pipelines::window_prepared() const noexcept
{
    return windowPrepared.load(std::memory_order_acquire);
}

void Pipelines::prepare_window()
{
    const LogOperation preparation("DirectX 12 window pipelines");
    compute(PipelineType::eShape2D);
    compute(PipelineType::eClear);
    compute(PipelineType::eComposite2D);
    windowPrepared.store(true, std::memory_order_release);
}

ID3D12CommandQueue* Pipelines::command_queue()
{
    std::call_once(queueInitialisation, [this] {
        D3D12_COMMAND_QUEUE_DESC description {};
        description.Type = D3D12_COMMAND_LIST_TYPE_DIRECT;
        check(device->CreateCommandQueue(&description, IID_PPV_ARGS(queue.GetAddressOf())),
            "Create DirectX 12 queue");
    });
    return queue.Get();
}

std::shared_ptr<Pipelines> adapter_pipelines(const ComPtr<ID3D12Device>& device)
{
    static std::mutex mutex;
    static std::vector<std::shared_ptr<Pipelines>> adapters;
    std::lock_guard lock(mutex);
    std::erase_if(adapters, [](const auto& adapter) { return FAILED(adapter->device->GetDeviceRemovedReason()); });
    for (const auto& adapter : adapters)
        if (adapter->device.Get() == device.Get()) return adapter;
    auto created = std::make_shared<Pipelines>(device);
    adapters.push_back(created);
    return created;
}

}
