#pragma once

namespace godrays::render::stereo_diagnostic_shaders
{
    inline constexpr char vertex[] = R"(
struct VertexOutput
{
    float4 position : SV_POSITION;
    float2 atlasUv : TEXCOORD0;
};

VertexOutput main(uint vertexId : SV_VertexID)
{
    const float2 positions[3] = {
        float2(-1.0f, 1.0f),
        float2(3.0f, 1.0f),
        float2(-1.0f, -3.0f)
    };
    const float2 coordinates[3] = {
        float2(0.0f, 0.0f),
        float2(2.0f, 0.0f),
        float2(0.0f, 2.0f)
    };

    VertexOutput output;
    output.position = float4(positions[vertexId], 0.0f, 1.0f);
    output.atlasUv = coordinates[vertexId];
    return output;
}
)";

    inline constexpr char pixel[] = R"(
struct PixelInput
{
    float4 position : SV_POSITION;
    float2 atlasUv : TEXCOORD0;
};

cbuffer Reconstruction : register(b0)
{
    column_major float4x4 inverseComposite[2];
    float4 eyeOrigin[2];
    float4 parameters;
    float4 shadowRows[24];
    uint4 shadowState;
};

Texture2D<float> sceneDepth : register(t0);
Texture2DArray<float> directionalShadow : register(t1);
SamplerState pointClamp : register(s0);

float3 projectShadowPosition(
    uint eye,
    uint cascade,
    float3 relativePosition)
{
    const uint firstRow = (eye * 4u + cascade) * 3u;
    const float4 position = float4(relativePosition, 1.0f);
    return float3(
        dot(shadowRows[firstRow + 0u], position),
        dot(shadowRows[firstRow + 1u], position),
        dot(shadowRows[firstRow + 2u], position));
}

bool insideShadowVolume(float3 coordinate)
{
    return all(coordinate >= 0.0f) && all(coordinate <= 1.0f);
}

float4 main(PixelInput input) : SV_Target
{
    const uint eye = input.atlasUv.x < 0.5f ? 0 : 1;
    const float2 eyeUv = float2(
        frac(input.atlasUv.x * 2.0f),
        input.atlasUv.y);
    const float depth = sceneDepth.SampleLevel(
        pointClamp,
        input.atlasUv,
        0.0f);
    const bool conventionalDepth = parameters.x < 4.5f;
    const bool sky = conventionalDepth ?
        depth >= 0.999999f :
        depth <= 0.000001f;

    const float4 clip = float4(
        eyeUv.x * 2.0f - 1.0f,
        1.0f - eyeUv.y * 2.0f,
        depth,
        1.0f);
    const float4 relativeHomogeneous = mul(
        inverseComposite[eye],
        clip);
    const float validW = abs(relativeHomogeneous.w) > 1.0e-7f ?
        relativeHomogeneous.w :
        1.0f;
    const float3 relativePosition =
        relativeHomogeneous.xyz / validW;
    if (sky || parameters.w <= 0.5f || shadowState.x == 0u) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    const uint firstMatrixBit = 1u << (eye * 4u);
    const uint secondMatrixBit = firstMatrixBit << 1u;
    const bool firstMatrixReady =
        (shadowState.y & firstMatrixBit) != 0u &&
        (shadowState.z & firstMatrixBit) != 0u;
    const bool secondMatrixReady =
        (shadowState.y & secondMatrixBit) != 0u &&
        (shadowState.z & secondMatrixBit) != 0u;
    const float3 firstCoordinate = projectShadowPosition(
        eye,
        0u,
        relativePosition);
    const float3 secondCoordinate = projectShadowPosition(
        eye,
        1u,
        relativePosition);
    const bool firstInside = firstMatrixReady &&
        insideShadowVolume(firstCoordinate);
    const bool secondInside = secondMatrixReady &&
        insideShadowVolume(secondCoordinate);
    if (!firstInside && !secondInside) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }

    // Prefer the tighter first projection wherever it contains the current
    // reconstructed surface. The native split/blend comparison is deliberately
    // deferred until its separate depth-domain constants are qualified.
    const uint cascade = firstInside ? 0u : 1u;
    const float3 shadowCoordinate = firstInside ?
        firstCoordinate : secondCoordinate;
    const float shadowDepth = directionalShadow.SampleLevel(
        pointClamp,
        float3(shadowCoordinate.xy, (float)cascade),
        0.0f);

    const float2 cellPhase = abs(
        frac(shadowCoordinate.xy * 32.0f) - 0.5f);
    const float projectedGrid = smoothstep(
        0.455f,
        0.495f,
        max(cellPhase.x, cellPhase.y));
    const float rawDepthContrast = saturate(
        (1.0f - shadowDepth) * 512.0f);
    const float signal = max(projectedGrid, rawDepthContrast * 0.65f);
    const float3 cascadeColor = cascade == 0u ?
        float3(0.0f, 0.9f, 1.0f) :
        float3(1.0f, 0.2f, 0.75f);
    const float3 outputColor = lerp(
        cascadeColor * 0.18f,
        cascadeColor,
        signal);
    const float outputAlpha = lerp(0.2f, 0.58f, signal);
    return float4(outputColor, outputAlpha);
}
)";
}
