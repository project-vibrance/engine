// Copyright 2026 59xa
// SPDX-License-Identifier: Apache-2.0

Texture2D<float4> scene : register(t0);
SamplerState linearClamp : register(s0);

float4 main(float2 uv : TEXCOORD0) : SV_Target
{
    return scene.SampleLevel(linearClamp, uv, 0);
}
