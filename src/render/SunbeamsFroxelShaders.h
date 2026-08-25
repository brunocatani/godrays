#pragma once

namespace godrays::render::sunbeams_froxel_shaders
{
    inline constexpr char generate[] = R"(
cbuffer WorldVolume : register(b0)
{
    float4 CascadeData;
    float4 SunDirection;
    float4 VolumeData;
    float4 AirScatter;
    float4 ForwardScatter;
    float4 BackScatter;
    float4 MediumData;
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

cbuffer SamplingData : register(b4)
{
    float4 SamplingParameters;
};

cbuffer ImageSpaceConstants : register(b5)
{
    float4 Reserved0;
    float4 TexelSize;
    float4 CameraParams;
    float4 SunParams;
    float4 GlareColor;
};

Texture2DArray<float> DirectionalShadow : register(t0);
SamplerComparisonState ShadowComparison : register(s0);
RWTexture3D<float4> AtmosphereVolume : register(u0);

static const float InverseFourPi = 0.0795774715f;

bool finiteValue(float value)
{
    return (asuint(value) & 0x7F800000u) != 0x7F800000u;
}

bool finiteValue3(float3 value)
{
    return all(
        (asuint(value) & 0x7F800000u) != 0x7F800000u);
}

float worldDirectionNoise(float3 worldDirection)
{
    const float3 angularCoordinate = worldDirection * 4096.0f;
    return frac(
        52.9829189f * frac(dot(
            angularCoordinate,
            float3(0.06711056f, 0.00583715f, 0.07121243f))));
}

float intervalJitter(float3 worldDirection, uint slice)
{
    return frac(
        worldDirectionNoise(worldDirection) +
        SamplingParameters.x +
        (float)slice * 0.61803398875f);
}

float henyeyGreenstein(float cosTheta, float g)
{
    const float clampedG = clamp(g, -0.99f, 0.99f);
    const float g2 = clampedG * clampedG;
    const float denominator = max(
        1.0f + g2 - 2.0f * clampedG * cosTheta,
        1.0e-5f);
    return InverseFourPi *
        (1.0f - g2) / pow(denominator, 1.5f);
}

float nativeDepthFromSubmittedDepth(float depth)
{
    return depth <= 0.01f ?
        depth * 100.0f : depth * 1.01f - 0.01f;
}

float3 reconstructNativeRelativePosition(
    float2 fullPixelPosition,
    uint eye,
    float depth)
{
    const bool compressedNearDepth = depth <= 0.01f;
    const float nativeDepth = nativeDepthFromSubmittedDepth(depth);
    const float baseClipX =
        fullPixelPosition.x * NativeLight[0].x * 2.0f - 1.0f;
    const float eyeClipOffset = eye == 0u ? 0.5f : -0.5f;
    const float nativeClipX =
        (baseClipX + eyeClipOffset * NativeStereoData[0].x) *
        (NativeStereoData[0].x + 1.0f);
    const float4 nativeClip = float4(
        nativeClipX,
        1.0f - fullPixelPosition.y * NativeLight[0].y * 2.0f,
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
    out bool inBounds)
{
    const float3 shadowCoordinate = projectNativeShadowPosition(
        eye,
        cascade,
        relativePosition);
    inBounds = finiteValue3(shadowCoordinate) &&
        all(shadowCoordinate.xy >= 0.0f) &&
        all(shadowCoordinate.xy <= 1.0f);
    if (!inBounds)
    {
        return 1.0f;
    }
    const float2 depthRange = cascade == 0u ?
        NativeLight[38].zw : NativeLight[39].zw;
    const float receiverDepth = shadowCoordinate.z -
        0.275f / max(depthRange.y - depthRange.x, 1.0e-7f);
    const float visibility = DirectionalShadow.SampleCmpLevelZero(
        ShadowComparison,
        float3(shadowCoordinate.xy, (float)cascade),
        receiverDepth);
    const float2 edgeDistance = min(
        shadowCoordinate.xy,
        1.0f - shadowCoordinate.xy);
    const float nearestEdgeDistance = min(
        edgeDistance.x,
        edgeDistance.y);
    const float shadowTexelSize = max(
        abs(NativeLight[37].z),
        abs(NativeLight[37].w));
    const float edgeCoverage = smoothstep(
        0.0f,
        max(shadowTexelSize * 16.0f, 1.0e-4f),
        nearestEdgeDistance);
    return lerp(1.0f, visibility, edgeCoverage);
}

float sampleNativeWorldShadow(uint eye, float3 relativePosition)
{
    const float nativeDepth = projectNativeDepth(
        eye,
        relativePosition);
    const float splitNear = NativeLight[11].x;
    const float splitFar = NativeLight[12].x;
    const bool firstRequested = nativeDepth < splitFar;
    const bool secondRequested = nativeDepth > splitNear;
    float firstVisibility = 1.0f;
    bool firstInBounds = false;
    if (firstRequested)
    {
        firstVisibility = sampleNativeCascade(
            eye,
            0u,
            relativePosition,
            firstInBounds);
    }
    float secondVisibility = 1.0f;
    bool secondInBounds = false;
    if (secondRequested)
    {
        secondVisibility = sampleNativeCascade(
            eye,
            1u,
            relativePosition,
            secondInBounds);
    }
    if (!firstInBounds && !secondRequested)
    {
        secondVisibility = sampleNativeCascade(
            eye,
            1u,
            relativePosition,
            secondInBounds);
    }
    if (!secondInBounds && !firstRequested)
    {
        firstVisibility = sampleNativeCascade(
            eye,
            0u,
            relativePosition,
            firstInBounds);
    }
    if (!firstInBounds && !secondInBounds)
    {
        return 1.0f;
    }
    const float blendLinear = saturate(
        (nativeDepth - splitNear) /
        max(splitFar - splitNear, 1.0e-7f));
    const float blend = blendLinear * blendLinear *
        (3.0f - 2.0f * blendLinear);
    if (nativeDepth < splitNear)
    {
        return firstInBounds ? firstVisibility : secondVisibility;
    }
    if (nativeDepth > splitFar)
    {
        return secondInBounds ? secondVisibility : firstVisibility;
    }
    if (!firstInBounds)
    {
        return secondVisibility;
    }
    if (!secondInBounds)
    {
        return firstVisibility;
    }
    return lerp(firstVisibility, secondVisibility, blend);
}

[numthreads(8, 8, 4)]
void main(uint3 dispatchId : SV_DispatchThreadID)
{
    uint volumeWidth;
    uint volumeHeight;
    uint volumeDepth;
    AtmosphereVolume.GetDimensions(
        volumeWidth,
        volumeHeight,
        volumeDepth);
    if (any(dispatchId >= uint3(
            volumeWidth,
            volumeHeight,
            volumeDepth)))
    {
        return;
    }
    if (VolumeData.w < 0.5f)
    {
        AtmosphereVolume[dispatchId] = 0.0f.xxxx;
        return;
    }

    const uint eyeWidth = volumeWidth >> 1u;
    const uint eye = dispatchId.x < eyeWidth ? 0u : 1u;
    const uint eyeX = dispatchId.x - eye * eyeWidth;
    const float3 stepCoefficients[8] = {
        float3(0.0f, 0.0f, 0.0f),
        float3(0.0f, 0.0f, 0.001f),
        float3(0.0f, 0.001f, 0.0f),
        float3(0.0f, 0.001f, 0.001f),
        float3(0.001f, 0.0f, 0.0f),
        float3(0.001f, 0.0f, 0.001f),
        float3(0.001f, 0.001f, 0.0f),
        float3(0.001f, 0.001f, 0.001f)
    };
    const uint iteration = (uint)SamplingParameters.y & 7u;
    const float3 step = stepCoefficients[iteration];
    const float2 eyeTexel = 0.5f / float2(eyeWidth, volumeHeight);
    const float2 eyeUv = clamp(
        (float2(eyeX, dispatchId.y) + 0.5f) /
            float2(eyeWidth, volumeHeight) + step.xy,
        eyeTexel,
        1.0f - eyeTexel);
    const float2 packedUv = float2(
        ((float)eye + eyeUv.x) * 0.5f,
        eyeUv.y);
    const float2 fullPixelPosition = packedUv /
        max(NativeLight[0].xy, 1.0e-7f);
    const float3 rayEnd = reconstructNativeRelativePosition(
        fullPixelPosition,
        eye,
        0.999f);
    const float rayEndLength = length(rayEnd);
    if (!finiteValue3(rayEnd) ||
        !finiteValue(rayEndLength) ||
        rayEndLength <= 1.0e-4f)
    {
        AtmosphereVolume[dispatchId] = 0.0f.xxxx;
        return;
    }
    const float3 viewDirection = rayEnd / rayEndLength;

    const float extinctionDistance = max(VolumeData.z, 1.0e-4f);
    const float terminalTransmittance = exp(
        -VolumeData.x / extinctionDistance);
    const float inverseSliceCount = rcp((float)volumeDepth);
    const float startFraction =
        (float)dispatchId.z * inverseSliceCount;
    const float endFraction =
        (float)(dispatchId.z + 1u) * inverseSliceCount;
    const float startTransmittance = lerp(
        1.0f,
        terminalTransmittance,
        startFraction);
    const float endTransmittance = lerp(
        1.0f,
        terminalTransmittance,
        endFraction);
    const float jitter = frac(
        intervalJitter(viewDirection, dispatchId.z) + step.z);
    const float sampledTransmittance = lerp(
        startTransmittance,
        endTransmittance,
        jitter);
    const float eyeDistance = -extinctionDistance * log(
        max(sampledTransmittance, 1.0e-7f));
    if (!finiteValue(eyeDistance))
    {
        AtmosphereVolume[dispatchId] = 0.0f.xxxx;
        return;
    }

    const float sampledVisibility = sampleNativeWorldShadow(
        eye,
        viewDirection * eyeDistance);
    const float visibility = finiteValue(sampledVisibility) ?
        saturate(sampledVisibility) : 0.0f;
    const float sunLengthSquared = dot(
        SunDirection.xyz,
        SunDirection.xyz);
    const float3 normalizedSunDirection =
        finiteValue(sunLengthSquared) && sunLengthSquared > 1.0e-8f ?
        SunDirection.xyz * rsqrt(sunLengthSquared) :
        float3(0.0f, 0.0f, 0.0f);
    const float sourceAlignment = clamp(dot(
        viewDirection,
        normalizedSunDirection), -1.0f, 1.0f);
    const float forwardPhase = henyeyGreenstein(
        sourceAlignment,
        MediumData.x);
    const float backPhase = henyeyGreenstein(
        sourceAlignment,
        -abs(MediumData.y));
    const float3 scatteringCoefficient =
        max(AirScatter.rgb, 0.0f.xxx) * InverseFourPi +
        max(ForwardScatter.rgb, 0.0f.xxx) * max(forwardPhase, 0.0f) +
        max(BackScatter.rgb, 0.0f.xxx) * max(backPhase, 0.0f);
    const float3 totalExtinction = max(
        AirScatter.rgb + ForwardScatter.rgb + BackScatter.rgb,
        1.0e-7f.xxx);
    const float referenceExtinction = max(MediumData.w, 1.0e-7f);
    const float sliceOpticalDepth = max(
        log(max(startTransmittance, 1.0e-7f) /
            max(endTransmittance, 1.0e-7f)),
        0.0f);
    const float3 extinctionRatio =
        totalExtinction / referenceExtinction;
    const float3 sliceTransmittance = exp(
        -sliceOpticalDepth * extinctionRatio);
    const float3 lightColor =
        max(GlareColor.rgb, 0.0f.xxx) *
        max(SunParams.z, 0.0f) *
        max(MediumData.z, 0.0f);
    const float3 sourceRadiance =
        lightColor * visibility * scatteringCoefficient;
    const float3 sliceLighting = sourceRadiance *
        (1.0f.xxx - sliceTransmittance) / totalExtinction;
    AtmosphereVolume[dispatchId] =
        finiteValue3(sliceLighting) && finiteValue(sliceOpticalDepth) ?
        float4(max(sliceLighting, 0.0f.xxx), sliceOpticalDepth) :
        0.0f.xxxx;
}
)";

    inline constexpr char integrate[] = R"(
cbuffer WorldVolume : register(b0)
{
    float4 CascadeData;
    float4 SunDirection;
    float4 VolumeData;
    float4 AirScatter;
    float4 ForwardScatter;
    float4 BackScatter;
    float4 MediumData;
};

RWTexture3D<float4> AtmosphereVolume : register(u0);

[numthreads(8, 8, 1)]
void main(uint3 dispatchId : SV_DispatchThreadID)
{
    uint volumeWidth;
    uint volumeHeight;
    uint volumeDepth;
    AtmosphereVolume.GetDimensions(
        volumeWidth,
        volumeHeight,
        volumeDepth);
    if (dispatchId.x >= volumeWidth || dispatchId.y >= volumeHeight)
    {
        return;
    }
    const float3 totalExtinction = max(
        AirScatter.rgb + ForwardScatter.rgb + BackScatter.rgb,
        1.0e-7f.xxx);
    const float referenceExtinction = max(MediumData.w, 1.0e-7f);
    const float3 extinctionRatio =
        totalExtinction / referenceExtinction;
    float3 accumulatedLighting = 0.0f.xxx;
    float accumulatedOpticalDepth = 0.0f;
    [loop]
    for (uint slice = 0u; slice < volumeDepth; ++slice)
    {
        const uint3 coordinate = uint3(dispatchId.xy, slice);
        const float4 sliceData = AtmosphereVolume[coordinate];
        const float3 accumulatedTransmittance = exp(
            -accumulatedOpticalDepth * extinctionRatio);
        accumulatedLighting +=
            max(sliceData.rgb, 0.0f.xxx) * accumulatedTransmittance;
        accumulatedOpticalDepth += max(sliceData.a, 0.0f);
        AtmosphereVolume[coordinate] = float4(
            max(accumulatedLighting, 0.0f.xxx),
            accumulatedOpticalDepth);
    }
}
)";
}
