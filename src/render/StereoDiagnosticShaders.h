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

float4 main(PixelInput input) : SV_Target
{
    const float eyeX = frac(input.atlasUv.x * 2.0f);
    const float2 eyeUv = float2(eyeX, input.atlasUv.y);
    const float edgeDistance = min(
        min(eyeUv.x, 1.0f - eyeUv.x),
        min(eyeUv.y, 1.0f - eyeUv.y));
    const float border = 1.0f - step(0.0125f, edgeDistance);
    const float verticalCross =
        (1.0f - step(0.0125f, abs(eyeUv.x - 0.5f))) *
        (1.0f - step(0.14f, abs(eyeUv.y - 0.5f)));
    const float horizontalCross =
        (1.0f - step(0.0125f, abs(eyeUv.y - 0.5f))) *
        (1.0f - step(0.14f, abs(eyeUv.x - 0.5f)));
    const float marker = saturate(max(
        border,
        max(verticalCross, horizontalCross)));
    const float3 eyeColor = input.atlasUv.x < 0.5f ?
        float3(1.0f, 0.16f, 0.04f) :
        float3(0.04f, 0.82f, 1.0f);
    return float4(eyeColor, marker * 0.70f);
}
)";
}
