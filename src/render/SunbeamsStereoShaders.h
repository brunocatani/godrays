#pragma once

namespace godrays::render::sunbeams_stereo_shaders
{
    // ImageSpace[126] is the retained FO4VR ISSunbeams pass. The stock pixel
    // shader receives a side-by-side render target but traces both halves in
    // the full packed UV domain toward one mono SunParams.x coordinate. Keep
    // Bethesda's mask, sample count, intensity, fade, and image contribution.
    // Convert the horizontal ray to an eye-local domain and preserve the
    // unclamped shared source published by SunbeamsWorldFix. When the source
    // is off screen, clip the sampled ray segment to the current eye and
    // redistribute all 128 samples over that visible segment. This preserves
    // direction without cross-eye reads or repeated edge-texel amplification.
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
    const float sunLocalX = SunParams.x;
    const float eyeMinX = eyeBase + TexelSize.x * 0.5f;
    const float eyeMaxX = eyeBase + 0.5f - TexelSize.x * 0.5f;
    const float eyeMinY = TexelSize.y * 0.5f;
    const float eyeMaxY = 1.0f - TexelSize.y * 0.5f;
    const float2 rayToSource = float2(
        (sunLocalX - eyeLocalX) * 0.5f,
        (1.0f - SunParams.y) - packedUv.y);

    float sampleExtent = 1.0f;
    if (rayToSource.x > 0.0f)
    {
        sampleExtent = min(
            sampleExtent,
            (eyeMaxX - packedUv.x) / rayToSource.x);
    }
    else if (rayToSource.x < 0.0f)
    {
        sampleExtent = min(
            sampleExtent,
            (eyeMinX - packedUv.x) / rayToSource.x);
    }
    if (rayToSource.y > 0.0f)
    {
        sampleExtent = min(
            sampleExtent,
            (eyeMaxY - packedUv.y) / rayToSource.y);
    }
    else if (rayToSource.y < 0.0f)
    {
        sampleExtent = min(
            sampleExtent,
            (eyeMinY - packedUv.y) / rayToSource.y);
    }
    const float2 rayStep = rayToSource * saturate(sampleExtent) / 128.0f;

    float2 sampleUv = packedUv;
    float visibleSamples = 0.0f;
    [loop]
    for (uint sampleIndex = 0u; sampleIndex < 128u; ++sampleIndex)
    {
        const float2 maskUv = float2(
            clamp(sampleUv.x, eyeMinX, eyeMaxX),
            clamp(sampleUv.y, eyeMinY, eyeMaxY));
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
