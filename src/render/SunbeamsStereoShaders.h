#pragma once

namespace godrays::render::sunbeams_stereo_shaders
{
    // ImageSpace[126] is the retained FO4VR ISSunbeams pass. The legacy
    // branch preserves the proven eye-local 128-sample correction and is the
    // fail-closed path whenever the world-volume contract is unavailable.
    // The world branch deliberately does not consume the pass-owned t1 mask:
    // runtime evidence proved that mask is camera-relative. It reconstructs
    // absolute position from the paired packed scene depth and integrates
    // visibility through the exact native two-cascade directional atlas.
    inline constexpr char pixel[] = R"(
cbuffer ImageSpaceConstants : register(b2)
{
    float4 Reserved0;
    float4 TexelSize;
    float4 CameraParams;
    float4 SunParams;
    float4 GlareColor;
};

cbuffer WorldVolume : register(b3)
{
    column_major float4x4 InverseComposite[2];
    float4 EyeOrigin[2];
    float4 ShadowRows[2][3];
    float4 CascadeData;
    float4 SunDirection;
    float4 VolumeData;
};

Texture2D Image : register(t0);
Texture2D Normal : register(t1);
Texture2D<float> SceneDepth : register(t2);
Texture2DArray<float> DirectionalShadow : register(t3);
SamplerState ImageSampler : register(s0);
SamplerState NormalSampler : register(s1);
SamplerComparisonState ShadowComparison : register(s2);

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

float legacySunbeamsGlare(float2 packedUv)
{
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

    return visibleSamples * GlareColor.x * SunParams.z * 0.0015625f;
}

float sampleWorldShadow(float3 absolutePosition, float eyeDistance)
{
    const uint cascade = eyeDistance <= CascadeData.x ? 0u : 1u;
    const float4 position = float4(absolutePosition, 1.0f);
    const float3 shadowCoordinate = float3(
        dot(ShadowRows[cascade][0], position),
        dot(ShadowRows[cascade][1], position),
        dot(ShadowRows[cascade][2], position));
    if (any(shadowCoordinate.xy < 0.0f) ||
        any(shadowCoordinate.xy > 1.0f))
    {
        return 0.0f;
    }
    // Match the native DFLight path: projected depth is a comparison
    // reference, not texture addressing, and is intentionally not clipped.
    // Values just outside [0,1] still have defined shadow-test semantics.
    const float receiverBias = cascade == 0u ?
        VolumeData.z : VolumeData.w;
    return DirectionalShadow.SampleCmpLevelZero(
        ShadowComparison,
        float3(shadowCoordinate.xy, (float)cascade),
        shadowCoordinate.z - receiverBias);
}

float worldVolumeGlare(float2 packedUv)
{
    const uint eye = packedUv.x < 0.5f ? 0u : 1u;
    const float eyeBase = eye == 0u ? 0.0f : 0.5f;
    const float2 eyeUv = float2(
        saturate((packedUv.x - eyeBase) * 2.0f),
        saturate(packedUv.y));

    uint depthWidth;
    uint depthHeight;
    SceneDepth.GetDimensions(depthWidth, depthHeight);
    const uint2 depthCoordinate = min(
        uint2(packedUv * float2(depthWidth, depthHeight)),
        uint2(depthWidth - 1u, depthHeight - 1u));
    const float depth = SceneDepth.Load(int3(depthCoordinate, 0));
    const float4 clip = float4(
        eyeUv.x * 2.0f - 1.0f,
        1.0f - eyeUv.y * 2.0f,
        depth,
        1.0f);
    const float4 relativeHomogeneous = mul(
        InverseComposite[eye],
        clip);
    const float homogeneousW = abs(relativeHomogeneous.w) > 1.0e-7f ?
        relativeHomogeneous.w : 1.0f;
    const float3 relativePosition =
        relativeHomogeneous.xyz / homogeneousW;
    const float reconstructedDistance = length(relativePosition);
    const float rayLength = min(reconstructedDistance, VolumeData.x);
    if (rayLength <= 1.0e-4f)
    {
        return 0.0f;
    }
    const float3 viewDirection = relativePosition / reconstructedDistance;
    const uint sampleCount = (uint)VolumeData.y;
    const float sampleStep = rayLength / (float)sampleCount;
    float visibleSamples = 0.0f;
    [loop]
    for (uint sampleIndex = 0u; sampleIndex < 24u; ++sampleIndex)
    {
        const float eyeDistance =
            ((float)sampleIndex + 0.5f) * sampleStep;
        const float3 absolutePosition =
            EyeOrigin[eye].xyz + viewDirection * eyeDistance;
        visibleSamples += sampleWorldShadow(
            absolutePosition,
            eyeDistance);
    }

    const float averageVisibility = visibleSamples / (float)sampleCount;
    const float sourceAlignment = saturate(dot(
        viewDirection,
        normalize(SunDirection.xyz)));
    const float phase = lerp(
        SunDirection.w,
        1.0f,
        sourceAlignment * sourceAlignment);
    const float pathAttenuation = 1.0f - exp(-rayLength / 600.0f);
    return averageVisibility * phase * pathAttenuation *
        GlareColor.x * SunParams.z * 0.2f;
}

float4 main(PixelInput input) : SV_Target
{
    const float2 packedUv = input.uv;
    const float3 imageColor = Image.Sample(ImageSampler, packedUv).rgb;
    const bool worldContractValid =
        abs(CascadeData.w - 173.0f) < 0.01f &&
        VolumeData.y == 24.0f &&
        VolumeData.x > CascadeData.x &&
        CascadeData.x > 0.0f;
    const float glare = worldContractValid ?
        worldVolumeGlare(packedUv) :
        legacySunbeamsGlare(packedUv);
    return float4(imageColor + glare.xxx, 1.0f);
}
)";

    // This diagnostic runs against the same resources and constants as the
    // visible world-volume branch. It writes a fixed, bounded capture for
    // four receiver locations in each eye; it never changes the framebuffer.
    inline constexpr char receiverDiagnosticCompute[] = R"(
cbuffer WorldVolume : register(b0)
{
    column_major float4x4 InverseComposite[2];
    float4 EyeOrigin[2];
    float4 ShadowRows[2][3];
    float4 CascadeData;
    float4 SunDirection;
    float4 VolumeData;
};

Texture2D<float> SceneDepth : register(t0);
Texture2DArray<float> DirectionalShadow : register(t1);
SamplerComparisonState ShadowComparison : register(s0);
RWStructuredBuffer<float4> Results : register(u0);

float2 receiverUv(uint receiver)
{
    if (receiver == 0u)
    {
        return float2(0.5f, 0.5f);
    }
    if (receiver == 1u)
    {
        return float2(0.5f, 0.25f);
    }
    if (receiver == 2u)
    {
        return float2(0.5f, 0.75f);
    }
    return float2(0.75f, 0.5f);
}

[numthreads(8, 1, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint probe = dispatchThreadId.x;
    const uint eye = probe / 4u;
    const uint receiver = probe % 4u;
    const uint outputBase = probe * 27u;
    const float2 eyeUv = receiverUv(receiver);
    const float2 packedUv = float2(
        ((float)eye + eyeUv.x) * 0.5f,
        eyeUv.y);

    uint depthWidth;
    uint depthHeight;
    SceneDepth.GetDimensions(depthWidth, depthHeight);
    const uint2 depthCoordinate = min(
        uint2(packedUv * float2(depthWidth, depthHeight)),
        uint2(depthWidth - 1u, depthHeight - 1u));
    const float depth = SceneDepth.Load(int3(depthCoordinate, 0));
    const float4 clip = float4(
        eyeUv.x * 2.0f - 1.0f,
        1.0f - eyeUv.y * 2.0f,
        depth,
        1.0f);
    const float4 relativeHomogeneous = mul(
        InverseComposite[eye],
        clip);
    const float homogeneousW = abs(relativeHomogeneous.w) > 1.0e-7f ?
        relativeHomogeneous.w : 1.0f;
    const float3 relativePosition =
        relativeHomogeneous.xyz / homogeneousW;
    const float reconstructedDistance = length(relativePosition);
    const float rayLength = min(reconstructedDistance, VolumeData.x);
    Results[outputBase] = float4(
        depth,
        reconstructedDistance,
        rayLength,
        CascadeData.x);

    const float3 viewDirection = reconstructedDistance > 1.0e-4f ?
        relativePosition / reconstructedDistance : float3(0.0f, 0.0f, 0.0f);
    const float sampleStep = rayLength / 24.0f;
    float visibilitySum = 0.0f;
    float inBoundsCount = 0.0f;
    [loop]
    for (uint sampleIndex = 0u; sampleIndex < 24u; ++sampleIndex)
    {
        const float eyeDistance =
            ((float)sampleIndex + 0.5f) * sampleStep;
        const uint cascade = eyeDistance <= CascadeData.x ? 0u : 1u;
        const float3 absolutePosition =
            EyeOrigin[eye].xyz + viewDirection * eyeDistance;
        const float4 position = float4(absolutePosition, 1.0f);
        const float3 shadowCoordinate = float3(
            dot(ShadowRows[cascade][0], position),
            dot(ShadowRows[cascade][1], position),
            dot(ShadowRows[cascade][2], position));
        const bool inBounds =
            all(shadowCoordinate.xy >= 0.0f) &&
            all(shadowCoordinate.xy <= 1.0f);
        float visibility = -1.0f;
        if (inBounds)
        {
            const float receiverBias = cascade == 0u ?
                VolumeData.z : VolumeData.w;
            visibility = DirectionalShadow.SampleCmpLevelZero(
                ShadowComparison,
                float3(shadowCoordinate.xy, (float)cascade),
                shadowCoordinate.z - receiverBias);
            visibilitySum += visibility;
            inBoundsCount += 1.0f;
        }
        Results[outputBase + 1u + sampleIndex] =
            float4(shadowCoordinate, visibility);
    }

    const float sourceAlignment = reconstructedDistance > 1.0e-4f ?
        saturate(dot(viewDirection, normalize(SunDirection.xyz))) : 0.0f;
    const float phase = lerp(
        SunDirection.w,
        1.0f,
        sourceAlignment * sourceAlignment);
    Results[outputBase + 25u] = float4(
        visibilitySum,
        inBoundsCount,
        sourceAlignment,
        phase);
    Results[outputBase + 26u] = float4(
        viewDirection,
        sampleStep);
}
)";
}
