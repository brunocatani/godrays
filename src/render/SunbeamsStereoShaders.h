#pragma once

namespace godrays::render::sunbeams_stereo_shaders
{
    // ImageSpace[126] is the retained FO4VR ISSunbeams pass. The legacy
    // branch preserves the proven eye-local 128-sample correction and is the
    // fail-closed path whenever the world-volume contract is unavailable.
    // The world branch deliberately does not consume the pass-owned t1 mask:
    // runtime evidence proved that mask is camera-relative. It uses the exact
    // native DFLight stereo-camera reconstruction, per-eye cascade matrices,
    // projected-depth cascade blending, comparison bias, sampler, and paired
    // directional atlas. The 32-sample path integral uses a receiver-
    // independent optical-distance lattice across the complete volume range.
    // Opaque depth clips only the final interval and never rescales the
    // preceding sample positions.
    // Detected lit/occluded transitions receive three bounded refinement
    // samples. This resolves fractional illuminated path length without a
    // spatial or temporal phase pattern across the framebuffer.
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

static const float OpticalSampleEdges[33] = {
    0.000000000f,
    0.006306274f,
    0.012817885f,
    0.019548657f,
    0.026513858f,
    0.033730409f,
    0.041217132f,
    0.048995046f,
    0.057087722f,
    0.065521714f,
    0.074327085f,
    0.083538056f,
    0.093193802f,
    0.103339469f,
    0.114027441f,
    0.125318983f,
    0.137286366f,
    0.150015674f,
    0.163610562f,
    0.178197390f,
    0.193932386f,
    0.211011861f,
    0.229687224f,
    0.250287740f,
    0.273256422f,
    0.299209327f,
    0.329039360f,
    0.364111875f,
    0.406670886f,
    0.460804696f,
    0.535261402f,
    0.655208921f,
    1.000000000f
};

static const float MaximumHdrChannel = 65000.0f;

bool finiteValue(float value)
{
    return (asuint(value) & 0x7F800000u) != 0x7F800000u;
}

bool finiteValue3(float3 value)
{
    return all(
        (asuint(value) & 0x7F800000u) != 0x7F800000u);
}

bool finiteValue4(float4 value)
{
    return all(
        (asuint(value) & 0x7F800000u) != 0x7F800000u);
}

float opticalSampleEdge(uint edge)
{
    return OpticalSampleEdges[edge] * VolumeData.x;
}

float opticalTransmittance(float eyeDistance)
{
    return exp(-eyeDistance / VolumeData.z);
}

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

float projectNativeDepth(uint eye, float3 relativePosition)
{
    const float4 position = float4(relativePosition, 1.0f);
    const uint projectionRow = 4u + eye * 4u;
    const float projectedDepth = dot(
        NativeCameraData[projectionRow + 2u],
        position);
    const float projectedW = dot(
        NativeCameraData[projectionRow + 3u],
        position);
    const float validW = abs(projectedW) > 1.0e-7f ?
        projectedW : 1.0f;
    return projectedDepth / validW;
}

float sampleNativeCascade(
    uint eye,
    uint cascade,
    float3 relativePosition)
{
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
    const float receiverDepth = shadowCoordinate.z -
        0.275f / max(depthRange.y - depthRange.x, 1.0e-7f);
    return DirectionalShadow.SampleCmpLevelZero(
        ShadowComparison,
        float3(shadowCoordinate.xy, (float)cascade),
        receiverDepth);
}

float sampleNativeWorldShadow(uint eye, float3 relativePosition)
{
    const float nativeDepth = projectNativeDepth(
        eye,
        relativePosition);
    const float splitNear = NativeLight[11].x;
    const float splitFar = NativeLight[12].x;
    float firstVisibility = 1.0f;
    if (nativeDepth < splitFar)
    {
        firstVisibility = sampleNativeCascade(
            eye,
            0u,
            relativePosition);
    }
    float secondVisibility = 1.0f;
    if (nativeDepth > splitNear)
    {
        secondVisibility = sampleNativeCascade(
            eye,
            1u,
            relativePosition);
    }
    const float blendLinear = saturate(
        (nativeDepth - splitNear) /
        max(splitFar - splitNear, 1.0e-7f));
    const float blend = blendLinear * blendLinear *
        (3.0f - 2.0f * blendLinear);
    return nativeDepth < splitNear ?
        firstVisibility :
        (nativeDepth > splitFar ?
            secondVisibility :
            lerp(firstVisibility, secondVisibility, blend));
}

float refineNativeShadowTransition(
    uint eye,
    float3 viewDirection,
    float firstDistance,
    float firstVisibility,
    float secondDistance,
    float secondVisibility)
{
    float lowerDistance = firstDistance;
    float upperDistance = secondDistance;
    const bool lowerLit = firstVisibility >= 0.5f;
    if (lowerLit == (secondVisibility >= 0.5f))
    {
        return (firstDistance + secondDistance) * 0.5f;
    }
    [unroll]
    for (uint iteration = 0u; iteration < 3u; ++iteration)
    {
        const float middleDistance =
            (lowerDistance + upperDistance) * 0.5f;
        const float middleVisibility = sampleNativeWorldShadow(
            eye,
            viewDirection * middleDistance);
        if ((middleVisibility >= 0.5f) == lowerLit)
        {
            lowerDistance = middleDistance;
        }
        else
        {
            upperDistance = middleDistance;
        }
    }
    return (lowerDistance + upperDistance) * 0.5f;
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
    if (!finiteValue(depth))
    {
        return 0.0f;
    }
    const float3 relativePosition = reconstructNativeRelativePosition(
        input.position.xy,
        eye,
        depth);
    const float reconstructedDistance = length(relativePosition);
    const float rayLength = min(reconstructedDistance, VolumeData.x);
    if (!finiteValue3(relativePosition) ||
        !finiteValue(reconstructedDistance) ||
        !finiteValue(rayLength) ||
        rayLength <= 1.0e-4f)
    {
        return 0.0f;
    }
    const float3 viewDirection = relativePosition / reconstructedDistance;
    float integratedScattering = 0.0f;
    float previousDistance = 0.0f;
    float previousVisibility = 0.0f;
    float previousTransmittance = 1.0f;
    bool previousSampleValid = false;
    [loop]
    for (uint sampleIndex = 0u; sampleIndex < 32u; ++sampleIndex)
    {
        const float intervalStart = opticalSampleEdge(sampleIndex);
        if (intervalStart >= rayLength)
        {
            break;
        }
        const float intervalEnd = min(
            opticalSampleEdge(sampleIndex + 1u),
            rayLength);
        const float eyeDistance =
            (intervalStart + intervalEnd) * 0.5f;
        const float sampledVisibility = sampleNativeWorldShadow(
            eye,
            viewDirection * eyeDistance);
        const float visibility = finiteValue(sampledVisibility) ?
            saturate(sampledVisibility) : 0.0f;
        const float sampledTransmittance =
            opticalTransmittance(eyeDistance);
        const float transmittance =
            finiteValue(sampledTransmittance) ?
            saturate(sampledTransmittance) : 0.0f;
        if (!previousSampleValid)
        {
            integratedScattering = visibility *
                (1.0f - transmittance);
            previousSampleValid = true;
        }
        else if ((previousVisibility >= 0.5f) !=
            (visibility >= 0.5f))
        {
            const float transitionDistance =
                refineNativeShadowTransition(
                    eye,
                    viewDirection,
                    previousDistance,
                    previousVisibility,
                    eyeDistance,
                    visibility);
            const float transitionTransmittance =
                opticalTransmittance(transitionDistance);
            integratedScattering +=
                previousVisibility *
                    (previousTransmittance -
                        transitionTransmittance) +
                visibility *
                    (transitionTransmittance - transmittance);
        }
        else
        {
            integratedScattering +=
                (previousVisibility + visibility) * 0.5f *
                (previousTransmittance - transmittance);
        }
        previousDistance = eyeDistance;
        previousVisibility = visibility;
        previousTransmittance = transmittance;
    }
    const float sampledReceiverTransmittance =
        opticalTransmittance(rayLength);
    const float receiverTransmittance =
        finiteValue(sampledReceiverTransmittance) ?
        saturate(sampledReceiverTransmittance) : 0.0f;
    integratedScattering += previousVisibility * max(
        previousTransmittance - receiverTransmittance,
        0.0f);

    const float sunDirectionLengthSquared = dot(
        SunDirection.xyz,
        SunDirection.xyz);
    const float3 normalizedSunDirection =
        finiteValue(sunDirectionLengthSquared) &&
            sunDirectionLengthSquared > 1.0e-8f ?
        SunDirection.xyz * rsqrt(sunDirectionLengthSquared) :
        float3(0.0f, 0.0f, 0.0f);
    const float sourceAlignment = saturate(dot(
        viewDirection,
        normalizedSunDirection));
    const float rawPhase = lerp(
        SunDirection.w,
        1.0f,
        sourceAlignment * sourceAlignment);
    const float phase = finiteValue(rawPhase) ? max(rawPhase, 0.0f) : 0.0f;
    const float rawGlare = integratedScattering * phase *
        GlareColor.x * SunParams.z * 0.2f;
    return finiteValue(rawGlare) ?
        clamp(rawGlare, 0.0f, MaximumHdrChannel) : 0.0f;
}

float4 main(PixelInput input) : SV_Target
{
    const float2 packedUv = input.uv;
    const float3 sampledImageColor =
        Image.Sample(ImageSampler, packedUv).rgb;
    const float3 imageColor = float3(
        finiteValue(sampledImageColor.r) ?
            clamp(sampledImageColor.r, 0.0f, MaximumHdrChannel) : 0.0f,
        finiteValue(sampledImageColor.g) ?
            clamp(sampledImageColor.g, 0.0f, MaximumHdrChannel) : 0.0f,
        finiteValue(sampledImageColor.b) ?
            clamp(sampledImageColor.b, 0.0f, MaximumHdrChannel) : 0.0f);
    const bool worldContractValid =
        finiteValue4(CascadeData) &&
        finiteValue4(SunDirection) &&
        finiteValue4(VolumeData) &&
        abs(CascadeData.w - 173.0f) < 0.01f &&
        VolumeData.y == 32.0f &&
        VolumeData.z > 0.0f &&
        VolumeData.w > 0.5f &&
        VolumeData.x > CascadeData.x &&
        CascadeData.x > 0.0f;
    const float rawGlare = worldContractValid ?
        worldVolumeGlare(input) :
        legacySunbeamsGlare(packedUv);
    const float glare = finiteValue(rawGlare) ?
        clamp(rawGlare, 0.0f, MaximumHdrChannel) : 0.0f;
    return float4(
        min(imageColor + glare.xxx, MaximumHdrChannel.xxx),
        1.0f);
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

static const float OpticalSampleEdges[33] = {
    0.000000000f,
    0.006306274f,
    0.012817885f,
    0.019548657f,
    0.026513858f,
    0.033730409f,
    0.041217132f,
    0.048995046f,
    0.057087722f,
    0.065521714f,
    0.074327085f,
    0.083538056f,
    0.093193802f,
    0.103339469f,
    0.114027441f,
    0.125318983f,
    0.137286366f,
    0.150015674f,
    0.163610562f,
    0.178197390f,
    0.193932386f,
    0.211011861f,
    0.229687224f,
    0.250287740f,
    0.273256422f,
    0.299209327f,
    0.329039360f,
    0.364111875f,
    0.406670886f,
    0.460804696f,
    0.535261402f,
    0.655208921f,
    1.000000000f
};

float opticalSampleEdge(uint edge)
{
    return OpticalSampleEdges[edge] * VolumeData.x;
}

float opticalTransmittance(float eyeDistance)
{
    return exp(-eyeDistance / VolumeData.z);
}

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

float projectNativeDepth(uint eye, float3 relativePosition)
{
    const float4 position = float4(relativePosition, 1.0f);
    const uint projectionRow = 4u + eye * 4u;
    const float projectedDepth = dot(
        NativeCameraData[projectionRow + 2u],
        position);
    const float projectedW = dot(
        NativeCameraData[projectionRow + 3u],
        position);
    const float validW = abs(projectedW) > 1.0e-7f ?
        projectedW : 1.0f;
    return projectedDepth / validW;
}

float sampleNativeCascade(
    uint eye,
    uint cascade,
    float3 relativePosition,
    out float3 shadowCoordinate,
    out bool inBounds)
{
    shadowCoordinate = projectNativeShadowPosition(
        eye,
        cascade,
        relativePosition);
    inBounds =
        all(shadowCoordinate.xy >= 0.0f) &&
        all(shadowCoordinate.xy <= 1.0f);
    if (!inBounds)
    {
        return 0.0f;
    }
    const float2 depthRange = cascade == 0u ?
        NativeLight[38].zw : NativeLight[39].zw;
    const float receiverDepth = shadowCoordinate.z -
        0.275f / max(depthRange.y - depthRange.x, 1.0e-7f);
    return DirectionalShadow.SampleCmpLevelZero(
        ShadowComparison,
        float3(shadowCoordinate.xy, (float)cascade),
        receiverDepth);
}

float sampleNativeWorldShadow(
    uint eye,
    float3 relativePosition,
    out float3 representativeCoordinate,
    out bool representativeInBounds)
{
    const float nativeDepth = projectNativeDepth(
        eye,
        relativePosition);
    const float splitNear = NativeLight[11].x;
    const float splitFar = NativeLight[12].x;
    float3 firstCoordinate = projectNativeShadowPosition(
        eye,
        0u,
        relativePosition);
    bool firstInBounds =
        all(firstCoordinate.xy >= 0.0f) &&
        all(firstCoordinate.xy <= 1.0f);
    float firstVisibility = 1.0f;
    if (nativeDepth < splitFar)
    {
        firstVisibility = sampleNativeCascade(
            eye,
            0u,
            relativePosition,
            firstCoordinate,
            firstInBounds);
    }
    float3 secondCoordinate = projectNativeShadowPosition(
        eye,
        1u,
        relativePosition);
    bool secondInBounds =
        all(secondCoordinate.xy >= 0.0f) &&
        all(secondCoordinate.xy <= 1.0f);
    float secondVisibility = 1.0f;
    if (nativeDepth > splitNear)
    {
        secondVisibility = sampleNativeCascade(
            eye,
            1u,
            relativePosition,
            secondCoordinate,
            secondInBounds);
    }
    const bool representativeFirst =
        nativeDepth <= (splitNear + splitFar) * 0.5f;
    representativeCoordinate = representativeFirst ?
        firstCoordinate : secondCoordinate;
    representativeInBounds = representativeFirst ?
        firstInBounds : secondInBounds;
    const float blendLinear = saturate(
        (nativeDepth - splitNear) /
        max(splitFar - splitNear, 1.0e-7f));
    const float blend = blendLinear * blendLinear *
        (3.0f - 2.0f * blendLinear);
    return nativeDepth < splitNear ?
        firstVisibility :
        (nativeDepth > splitFar ?
            secondVisibility :
            lerp(firstVisibility, secondVisibility, blend));
}

float refineNativeShadowTransition(
    uint eye,
    float3 viewDirection,
    float firstDistance,
    float firstVisibility,
    float secondDistance,
    float secondVisibility)
{
    float lowerDistance = firstDistance;
    float upperDistance = secondDistance;
    const bool lowerLit = firstVisibility >= 0.5f;
    if (lowerLit == (secondVisibility >= 0.5f))
    {
        return (firstDistance + secondDistance) * 0.5f;
    }
    [unroll]
    for (uint iteration = 0u; iteration < 3u; ++iteration)
    {
        const float middleDistance =
            (lowerDistance + upperDistance) * 0.5f;
        float3 middleCoordinate;
        bool middleInBounds;
        const float middleVisibility = sampleNativeWorldShadow(
            eye,
            viewDirection * middleDistance,
            middleCoordinate,
            middleInBounds);
        if ((middleVisibility >= 0.5f) == lowerLit)
        {
            lowerDistance = middleDistance;
        }
        else
        {
            upperDistance = middleDistance;
        }
    }
    return (lowerDistance + upperDistance) * 0.5f;
}

[numthreads(8, 1, 1)]
void main(uint3 dispatchThreadId : SV_DispatchThreadID)
{
    const uint probe = dispatchThreadId.x;
    const uint eye = probe / 4u;
    const uint receiver = probe % 4u;
    const uint outputBase = probe * 35u;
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
    const float3 viewDirection = reconstructedDistance > 1.0e-4f ?
        relativePosition / reconstructedDistance : float3(0.0f, 0.0f, 0.0f);
    Results[outputBase] = float4(
        depth,
        reconstructedDistance,
        rayLength,
        VolumeData.x);
    float integratedScattering = 0.0f;
    float previousDistance = 0.0f;
    float previousVisibility = 0.0f;
    float previousTransmittance = 1.0f;
    bool previousSampleValid = false;
    float inBoundsCount = 0.0f;
    [loop]
    for (uint sampleIndex = 0u; sampleIndex < 32u; ++sampleIndex)
    {
        const float intervalStart = opticalSampleEdge(sampleIndex);
        if (intervalStart >= rayLength)
        {
            Results[outputBase + 1u + sampleIndex] =
                float4(0.0f, 0.0f, 0.0f, -1.0f);
            continue;
        }
        const float intervalEnd = min(
            opticalSampleEdge(sampleIndex + 1u),
            rayLength);
        const float eyeDistance =
            (intervalStart + intervalEnd) * 0.5f;
        float3 shadowCoordinate;
        bool inBounds;
        const float visibility = sampleNativeWorldShadow(
            eye,
            viewDirection * eyeDistance,
            shadowCoordinate,
            inBounds);
        const float transmittance = opticalTransmittance(eyeDistance);
        if (!previousSampleValid)
        {
            integratedScattering = visibility *
                (1.0f - transmittance);
            previousSampleValid = true;
        }
        else if ((previousVisibility >= 0.5f) !=
            (visibility >= 0.5f))
        {
            const float transitionDistance =
                refineNativeShadowTransition(
                    eye,
                    viewDirection,
                    previousDistance,
                    previousVisibility,
                    eyeDistance,
                    visibility);
            const float transitionTransmittance =
                opticalTransmittance(transitionDistance);
            integratedScattering +=
                previousVisibility *
                    (previousTransmittance -
                        transitionTransmittance) +
                visibility *
                    (transitionTransmittance - transmittance);
        }
        else
        {
            integratedScattering +=
                (previousVisibility + visibility) * 0.5f *
                (previousTransmittance - transmittance);
        }
        previousDistance = eyeDistance;
        previousVisibility = visibility;
        previousTransmittance = transmittance;
        if (inBounds)
        {
            inBoundsCount += 1.0f;
        }
        Results[outputBase + 1u + sampleIndex] =
            float4(shadowCoordinate, inBounds ? visibility : -1.0f);
    }
    const float receiverTransmittance = opticalTransmittance(rayLength);
    integratedScattering += previousVisibility * max(
        previousTransmittance - receiverTransmittance,
        0.0f);

    const float sourceAlignment = reconstructedDistance > 1.0e-4f ?
        saturate(dot(viewDirection, normalize(SunDirection.xyz))) : 0.0f;
    const float phase = lerp(
        SunDirection.w,
        1.0f,
        sourceAlignment * sourceAlignment);
    Results[outputBase + 33u] = float4(
        integratedScattering,
        inBoundsCount,
        sourceAlignment,
        phase);
    Results[outputBase + 34u] = float4(
        viewDirection,
        VolumeData.z);
}
)";
}
