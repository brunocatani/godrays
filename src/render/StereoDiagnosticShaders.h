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
};

Texture2D<float> sceneDepth : register(t0);
Texture2DArray<float> directionalShadow : register(t1);
SamplerState pointClamp : register(s0);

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
    const float3 worldPosition =
        relativePosition + eyeOrigin[eye].xyz;
    const float distance = length(relativePosition);
    const float distanceScale = saturate(
        log2(1.0f + distance) / 13.0f);

    const float3 nearColor = float3(0.05f, 0.85f, 1.0f);
    const float3 middleColor = float3(0.25f, 1.0f, 0.16f);
    const float3 farColor = float3(1.0f, 0.12f, 0.04f);
    float3 falseColor = distanceScale < 0.5f ?
        lerp(nearColor, middleColor, distanceScale * 2.0f) :
        lerp(middleColor, farColor, distanceScale * 2.0f - 1.0f);

    const float3 gridPhase = abs(
        frac(worldPosition / 128.0f) - 0.5f);
    const float gridCoordinate = max(
        gridPhase.x,
        max(gridPhase.y, gridPhase.z));
    const float grid = smoothstep(0.475f, 0.497f, gridCoordinate);
    falseColor = lerp(falseColor, float3(1.0f, 1.0f, 1.0f), grid * 0.55f);

    float3 outputColor = sky ?
        float3(0.08f, 0.015f, 0.14f) :
        falseColor;
    float outputAlpha = 0.72f;

    // Preserve the qualified scene-depth visualization while exposing a
    // bounded 2x2 shadow-array inset in each eye. The left column is raw
    // depth; the right column expands lower-order variation so a valid but
    // tightly ranged shadow map cannot look accidentally constant.
    const float2 insetMinimum = float2(0.03f, 0.04f);
    const float2 insetMaximum = float2(0.47f, 0.42f);
    const bool insideShadowInset = parameters.w > 0.5f &&
        all(eyeUv >= insetMinimum) && all(eyeUv <= insetMaximum);
    if (insideShadowInset) {
        const float2 insetUv =
            (eyeUv - insetMinimum) / (insetMaximum - insetMinimum);
        const uint slice = min((uint)(insetUv.y * 2.0f), 1u);
        const float2 shadowUv = float2(
            frac(insetUv.x * 2.0f),
            frac(insetUv.y * 2.0f));
        const float shadowDepth = directionalShadow.SampleLevel(
            pointClamp,
            float3(shadowUv, (float)slice),
            0.0f);
        const float3 rawDepth = shadowDepth.xxx;
        const float3 expandedDepth = float3(
            shadowDepth,
            frac(shadowDepth * 64.0f),
            frac(shadowDepth * 4096.0f));
        outputColor = insetUv.x < 0.5f ? rawDepth : expandedDepth;
        outputAlpha = 0.96f;

        const float edge = min(
            min(insetUv.x, 1.0f - insetUv.x),
            min(insetUv.y, 1.0f - insetUv.y));
        const bool divider = abs(insetUv.x - 0.5f) < 0.006f ||
            abs(insetUv.y - 0.5f) < 0.008f;
        if (edge < 0.012f || divider) {
            outputColor = slice == 0 ?
                float3(0.0f, 0.9f, 1.0f) :
                float3(1.0f, 0.2f, 0.75f);
            outputAlpha = 1.0f;
        }
    }
    return float4(outputColor, outputAlpha);
}
)";
}
