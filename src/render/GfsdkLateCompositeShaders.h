#pragma once

namespace godrays::render::gfsdk_late_composite_shaders
{
    inline constexpr char vertex[] = R"(
struct VertexOutput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

VertexOutput main(uint vertexId : SV_VertexID)
{
    const float2 corner = float2(
        (vertexId << 1u) & 2u,
        vertexId & 2u);
    VertexOutput output;
    output.position = float4(
        corner.x * 2.0f - 1.0f,
        1.0f - corner.y * 2.0f,
        0.0f,
        1.0f);
    output.uv = corner;
    return output;
}
)";

    // Flat Fallout 4 calls GFSDK ApplyLighting after its retained image-space
    // sequence and adds the result to the current HDR render target. FO4VR
    // has no corresponding call. The plugin runs GFSDK on private per-eye HDR
    // textures, so this pass transfers only finite positive in-scattering to
    // the packed HDR target. Additive blending preserves every engine-owned
    // color component, including the sky.
    inline constexpr char pixel[] = R"(
Texture2D NativeEye0 : register(t0);
Texture2D NativeEye1 : register(t1);
Texture2D NativeInput0 : register(t2);
Texture2D NativeInput1 : register(t3);

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float4 main(PixelInput input) : SV_Target
{
    uint eyeWidth;
    uint eyeHeight;
    NativeEye0.GetDimensions(eyeWidth, eyeHeight);
    const uint2 packedPixel = uint2(input.position.xy);
    const bool rightEye = packedPixel.x >= eyeWidth;
    const uint2 eyePixel = uint2(
        rightEye ? packedPixel.x - eyeWidth : packedPixel.x,
        min(packedPixel.y, eyeHeight - 1u));
    const float3 nativeOutput = rightEye ?
        NativeEye1.Load(int3(eyePixel, 0)).rgb :
        NativeEye0.Load(int3(eyePixel, 0)).rgb;
    const float3 nativeInput = rightEye ?
        NativeInput1.Load(int3(eyePixel, 0)).rgb :
        NativeInput0.Load(int3(eyePixel, 0)).rgb;
    const float3 nativeDelta = nativeOutput - nativeInput;
    const bool finiteScattering =
        all(isfinite(nativeOutput)) &&
        all(isfinite(nativeInput)) &&
        all(isfinite(nativeDelta));
    return float4(
        finiteScattering ? max(nativeDelta, 0.0f) : 0.0f,
        0.0f);
}
)";
}
