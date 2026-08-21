#pragma once

namespace godrays::render::sunbeams_stereo_shaders
{
    // ImageSpace[126] is the retained FO4VR ISSunbeams pass. The legacy
    // branch preserves the proven eye-local 128-sample correction and is the
    // fail-closed path whenever the world-volume contract is unavailable.
    // The world branch deliberately does not consume the pass-owned t1 mask:
    // runtime evidence proved that mask is camera-relative. It uses the exact
    // native DFLight stereo-camera reconstruction, per-eye cascade matrices,
    // comparison bias, sampler, and paired directional atlas.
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
    float4 CascadeData;
    float4 SunDirection;
    float4 VolumeData;
};

cbuffer NativeDFLight : register(b4)
{
    float4 NativeLight[46];
};

cbuffer NativeStereo : register(b5)
{
    float4 NativeStereoData[1];
};

cbuffer NativeCamera : register(b6)
{
    float4 NativeCameraData[51];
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

float3 reconstructNativeRelativePosition(
    float2 pixelPosition,
    uint eye,
    float depth)
{
    const bool compressedNearDepth = depth <= 0.01f;
    const float nativeDepth = compressedNearDepth ?
        depth * 100.0f : depth * 1.01f - 0.01f;
    const float baseClipX =
        pixelPosition.x * NativeLight[0].x * 2.0f - 1.0f;
    const float eyeClipOffset = eye == 0u ? 0.5f : -0.5f;
    const float nativeClipX =
        (baseClipX + eyeClipOffset * NativeStereoData[0].x) *
        (NativeStereoData[0].x + 1.0f);
    const float4 nativeClip = float4(
        nativeClipX,
        1.0f - pixelPosition.y * NativeLight[0].y * 2.0f,
        nativeDepth,
        1.0f);
    const uint cameraRow = eye * 4u +
        (compressedNearDepth ? 40u : 32u);
    const float4 homogeneous = float4(
        dot(NativeCameraData[cameraRow + 0u], nativeClip),
        dot(NativeCameraData[cameraRow + 1u], nativeClip),
        dot(NativeCameraData[cameraRow + 2u], nativeClip),
        dot(NativeCameraData[cameraRow + 3u], nativeClip));
    const float homogeneousW = abs(homogeneous.w) > 1.0e-7f ?
        homogeneous.w : 1.0f;
    return homogeneous.xyz / homogeneousW;
}

float3 projectNativeShadowPosition(
    uint eye,
    uint cascade,
    float3 relativePosition)
{
    const float4 position = float4(relativePosition, 1.0f);
    const uint matrixRow = eye == 0u ?
        (cascade == 0u ? 13u : 16u) :
        (cascade == 0u ? 25u : 28u);
    return float3(
        dot(NativeLight[matrixRow + 0u], position),
        dot(NativeLight[matrixRow + 1u], position),
        dot(NativeLight[matrixRow + 2u], position));
}

float sampleNativeWorldShadow(
    uint eye,
    float3 relativePosition,
    float eyeDistance)
{
    const uint cascade = eyeDistance <= CascadeData.x ? 0u : 1u;
    const float3 shadowCoordinate = projectNativeShadowPosition(
        eye,
        cascade,
        relativePosition);
    if (any(shadowCoordinate.xy < 0.0f) ||
        any(shadowCoordinate.xy > 1.0f))
    {
        return 0.0f;
    }
    const float2 depthRange = cascade == 0u ?
        NativeLight[38].zw : NativeLight[39].zw;
    const float receiverBiasScale = cascade == 0u ? 0.275f : 1.0f;
    const float receiverDepth = shadowCoordinate.z -
        receiverBiasScale / (depthRange.y - depthRange.x);
    return DirectionalShadow.SampleCmpLevelZero(
        ShadowComparison,
        float3(shadowCoordinate.xy, (float)cascade),
        receiverDepth);
}

float worldVolumeGlare(PixelInput input)
{
    const float2 packedUv = input.uv;
    const uint eye = packedUv.x < 0.5f ? 0u : 1u;

    uint depthWidth;
    uint depthHeight;
    SceneDepth.GetDimensions(depthWidth, depthHeight);
    const uint2 depthCoordinate = min(
        uint2(packedUv * float2(depthWidth, depthHeight)),
        uint2(depthWidth - 1u, depthHeight - 1u));
    const float depth = SceneDepth.Load(int3(depthCoordinate, 0));
    const float3 relativePosition = reconstructNativeRelativePosition(
        input.position.xy,
        eye,
        depth);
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
        visibleSamples += sampleNativeWorldShadow(
            eye,
            viewDirection * eyeDistance,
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
        worldVolumeGlare(input) :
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
    float4 CascadeData;
    float4 SunDirection;
    float4 VolumeData;
};

cbuffer NativeDFLight : register(b1)
{
    float4 NativeLight[46];
};

cbuffer NativeStereo : register(b2)
{
    float4 NativeStereoData[1];
};

cbuffer NativeCamera : register(b3)
{
    float4 NativeCameraData[51];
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

float3 reconstructNativeRelativePosition(
    float2 pixelPosition,
    uint eye,
    float depth)
{
    const bool compressedNearDepth = depth <= 0.01f;
    const float nativeDepth = compressedNearDepth ?
        depth * 100.0f : depth * 1.01f - 0.01f;
    const float baseClipX =
        pixelPosition.x * NativeLight[0].x * 2.0f - 1.0f;
    const float eyeClipOffset = eye == 0u ? 0.5f : -0.5f;
    const float nativeClipX =
        (baseClipX + eyeClipOffset * NativeStereoData[0].x) *
        (NativeStereoData[0].x + 1.0f);
    const float4 nativeClip = float4(
        nativeClipX,
        1.0f - pixelPosition.y * NativeLight[0].y * 2.0f,
        nativeDepth,
        1.0f);
    const uint cameraRow = eye * 4u +
        (compressedNearDepth ? 40u : 32u);
    const float4 homogeneous = float4(
        dot(NativeCameraData[cameraRow + 0u], nativeClip),
        dot(NativeCameraData[cameraRow + 1u], nativeClip),
        dot(NativeCameraData[cameraRow + 2u], nativeClip),
        dot(NativeCameraData[cameraRow + 3u], nativeClip));
    const float homogeneousW = abs(homogeneous.w) > 1.0e-7f ?
        homogeneous.w : 1.0f;
    return homogeneous.xyz / homogeneousW;
}

float3 projectNativeShadowPosition(
    uint eye,
    uint cascade,
    float3 relativePosition)
{
    const float4 position = float4(relativePosition, 1.0f);
    const uint matrixRow = eye == 0u ?
        (cascade == 0u ? 13u : 16u) :
        (cascade == 0u ? 25u : 28u);
    return float3(
        dot(NativeLight[matrixRow + 0u], position),
        dot(NativeLight[matrixRow + 1u], position),
        dot(NativeLight[matrixRow + 2u], position));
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
    const float2 pixelPosition =
        float2(depthCoordinate) + float2(0.5f, 0.5f);
    const float3 relativePosition = reconstructNativeRelativePosition(
        pixelPosition,
        eye,
        depth);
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
        const float3 shadowCoordinate = projectNativeShadowPosition(
            eye,
            cascade,
            viewDirection * eyeDistance);
        const bool inBounds =
            all(shadowCoordinate.xy >= 0.0f) &&
            all(shadowCoordinate.xy <= 1.0f);
        float visibility = -1.0f;
        if (inBounds)
        {
            const float2 depthRange = cascade == 0u ?
                NativeLight[38].zw : NativeLight[39].zw;
            const float receiverBiasScale = cascade == 0u ?
                0.275f : 1.0f;
            const float receiverDepth = shadowCoordinate.z -
                receiverBiasScale / (depthRange.y - depthRange.x);
            visibility = DirectionalShadow.SampleCmpLevelZero(
                ShadowComparison,
                float3(shadowCoordinate.xy, (float)cascade),
                receiverDepth);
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
