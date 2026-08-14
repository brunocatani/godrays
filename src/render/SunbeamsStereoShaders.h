#pragma once

namespace godrays::render::sunbeams_stereo_shaders
{
    // ImageSpace[126] is the retained FO4VR ISSunbeams pass. The stock pixel
    // shader receives a side-by-side render target but traces both halves in
    // the full packed UV domain toward one mono SunParams.x coordinate. Keep
    // Bethesda's mask, sample count, intensity, fade, and image contribution.
    // Convert the ray to an eye-local domain. SunbeamsWorldFix replaces the
    // otherwise-unused CameraParams vector with left.xy/right.xy so each eye
    // traces toward its own unclamped projected source. Clamp only the mask
    // lookup so an off-axis ray never reads the other eye.
    inline constexpr char pixel[] = R"(
cbuffer ImageSpaceConstants : register(b2)
{
    float4 Reserved0;
    float4 TexelSize;
    float4 CameraParams;
    float4 SunParams;
    float4 GlareColor;
};

Texture2D Image : register(t0);
Texture2D Normal : register(t1);
SamplerState ImageSampler : register(s0);
SamplerState NormalSampler : register(s1);

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float4 main(PixelInput input) : SV_Target
{
    const float2 packedUv = input.uv;
    const float3 imageColor = Image.Sample(ImageSampler, packedUv).rgb;

    const float eyeIndex = packedUv.x >= 0.5f ? 1.0f : 0.0f;
    const float eyeBase = eyeIndex * 0.5f;
    const float eyeLocalX = saturate((packedUv.x - eyeBase) * 2.0f);
    const float2 sunLocal = eyeIndex > 0.5f ?
        CameraParams.zw : CameraParams.xy;
    const float eyeMinX = eyeBase + TexelSize.x * 0.5f;
    const float eyeMaxX = eyeBase + 0.5f - TexelSize.x * 0.5f;
    const float2 rayStep = float2(
        (sunLocal.x - eyeLocalX) * 0.5f,
        (1.0f - sunLocal.y) - packedUv.y) / 128.0f;

    float2 sampleUv = packedUv;
    float visibleSamples = 0.0f;
    [loop]
    for (uint sampleIndex = 0u; sampleIndex < 128u; ++sampleIndex)
    {
        const float2 maskUv = float2(
            clamp(sampleUv.x, eyeMinX, eyeMaxX),
            saturate(sampleUv.y));
        const float mask = Normal.SampleLevel(
            NormalSampler,
            maskUv,
            0.0f).x;
        visibleSamples += mask == 1.0f ? 1.0f : 0.0f;
        sampleUv += rayStep;
    }

    const float glare = visibleSamples * GlareColor.x * SunParams.z *
        0.0015625f;
    return float4(imageColor + glare.xxx, 1.0f);
}
)";
}
