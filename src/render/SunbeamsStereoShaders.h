#pragma once

namespace godrays::render::sunbeams_stereo_shaders
{
    // ImageSpace[126] is the retained FO4VR ISSunbeams pass. The stock pixel
    // shader receives a side-by-side render target but traces both halves in
    // the full packed UV domain toward one mono SunParams.x coordinate. Keep
    // Bethesda's mask, sample count, intensity, fade, and image contribution.
    // Convert the horizontal ray to an eye-local domain and preserve the
    // unclamped shared source published by SunbeamsWorldFix. Forward-facing
    // light retains Bethesda's radial pixel-to-source path. Rear-facing light
    // is tagged in SunParams.x and carries one oriented projected world-light
    // direction; every pixel then marches in parallel to the eye boundary
    // instead of converging on a camera-relative point. Both modes redistribute
    // all 128 samples over the in-eye segment without cross-eye reads or
    // repeated edge-texel amplification.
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
    const bool directionalSampling = SunParams.x > 14.0f;
    const float eyeMinX = eyeBase + TexelSize.x * 0.5f;
    const float eyeMaxX = eyeBase + 0.5f - TexelSize.x * 0.5f;
    const float eyeMinY = TexelSize.y * 0.5f;
    const float eyeMaxY = 1.0f - TexelSize.y * 0.5f;
    float2 sampleRay;
    float maximumSampleExtent;
    if (directionalSampling)
    {
        const float2 encodedDirection = float2(
            SunParams.x - 16.0f,
            SunParams.y);
        const float2 packedDirectionalVector = float2(
            encodedDirection.x * 0.5f,
            -encodedDirection.y);
        const float directionalLengthSquared = max(
            dot(packedDirectionalVector, packedDirectionalVector),
            1.0e-8f);
        sampleRay = packedDirectionalVector *
            rsqrt(directionalLengthSquared);
        maximumSampleExtent = 2.0f;
    }
    else
    {
        sampleRay = float2(
            (SunParams.x - eyeLocalX) * 0.5f,
            (1.0f - SunParams.y) - packedUv.y);
        maximumSampleExtent = 1.0f;
    }

    float sampleExtent = maximumSampleExtent;
    if (sampleRay.x > 0.0f)
    {
        sampleExtent = min(
            sampleExtent,
            (eyeMaxX - packedUv.x) / sampleRay.x);
    }
    else if (sampleRay.x < 0.0f)
    {
        sampleExtent = min(
            sampleExtent,
            (eyeMinX - packedUv.x) / sampleRay.x);
    }
    if (sampleRay.y > 0.0f)
    {
        sampleExtent = min(
            sampleExtent,
            (eyeMaxY - packedUv.y) / sampleRay.y);
    }
    else if (sampleRay.y < 0.0f)
    {
        sampleExtent = min(
            sampleExtent,
            (eyeMinY - packedUv.y) / sampleRay.y);
    }
    const float clippedSampleExtent = clamp(
        sampleExtent,
        0.0f,
        maximumSampleExtent);
    const float2 rayStep = sampleRay * clippedSampleExtent / 128.0f;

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
