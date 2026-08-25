#pragma once

namespace godrays::render::sunbeams_owned_shaders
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

    inline constexpr char hybridRaymarch[] = R"(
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

Texture2D<float> SceneDepth : register(t0);
Texture2DArray<float> DirectionalShadow : register(t1);
Texture3D<float4> IntegratedVolume : register(t2);
SamplerComparisonState ShadowComparison : register(s0);
SamplerState VolumeSampler : register(s1);

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

struct PixelOutput
{
    float4 atmosphere : SV_Target0;
    float receiverDepth : SV_Target1;
};

static const uint OpticalSampleCount = 64u;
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

float opticalSampleEdge(uint edge)
{
    const float normalized =
        (float)edge / (float)OpticalSampleCount;
    const float extinctionDistance = max(VolumeData.z, 1.0e-4f);
    const float terminalTransmittance = exp(
        -VolumeData.x / extinctionDistance);
    const float edgeTransmittance = lerp(
        1.0f,
        terminalTransmittance,
        normalized);
    return -extinctionDistance * log(
        max(edgeTransmittance, 1.0e-7f));
}

float opticalTransmittance(float eyeDistance)
{
    return exp(-eyeDistance / max(VolumeData.z, 1.0e-4f));
}

float worldDirectionNoise(float3 worldDirection)
{
    const float3 angularCoordinate = worldDirection * 4096.0f;
    return frac(
        52.9829189f * frac(dot(
            angularCoordinate,
            float3(0.06711056f, 0.00583715f, 0.07121243f))));
}

float intervalJitter(float3 worldDirection, uint sampleIndex)
{
    return frac(
        worldDirectionNoise(worldDirection) +
        SamplingParameters.x +
        (float)sampleIndex * 0.61803398875f);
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

float3 mediumExtinction()
{
    return max(
        AirScatter.rgb + ForwardScatter.rgb + BackScatter.rgb,
        1.0e-7f.xxx);
}

float3 mediumDirectionalScattering(float3 viewDirection)
{
    const float sunLengthSquared = dot(
        SunDirection.xyz,
        SunDirection.xyz);
    const float3 normalizedSunDirection =
        finiteValue(sunLengthSquared) && sunLengthSquared > 1.0e-8f ?
        SunDirection.xyz * rsqrt(sunLengthSquared) :
        float3(0.0f, 0.0f, 0.0f);
    const float cosTheta = clamp(dot(
        viewDirection,
        normalizedSunDirection), -1.0f, 1.0f);
    return
        max(AirScatter.rgb, 0.0f.xxx) * InverseFourPi +
        max(ForwardScatter.rgb, 0.0f.xxx) *
            max(henyeyGreenstein(cosTheta, MediumData.x), 0.0f) +
        max(BackScatter.rgb, 0.0f.xxx) *
            max(henyeyGreenstein(cosTheta, -abs(MediumData.y)), 0.0f);
}

float3 directionalLightColor()
{
    return max(GlareColor.rgb, 0.0f.xxx) *
        max(SunParams.z, 0.0f) *
        max(MediumData.z, 0.0f);
}

float4 integrateDetailedAtmosphere(
    uint eye,
    float3 viewDirection,
    float rayLength)
{
    const float3 totalExtinction = mediumExtinction();
    const float referenceExtinction = max(MediumData.w, 1.0e-7f);
    const float3 extinctionRatio =
        totalExtinction / referenceExtinction;
    const float3 scatteringCoefficient =
        mediumDirectionalScattering(viewDirection);
    const float3 lightColor = directionalLightColor();
    float3 accumulatedLighting = 0.0f.xxx;
    float accumulatedOpticalDepth = 0.0f;
    [loop]
    for (uint sampleIndex = 0u;
         sampleIndex < OpticalSampleCount;
         ++sampleIndex)
    {
        const float intervalStart = opticalSampleEdge(sampleIndex);
        if (intervalStart >= rayLength)
        {
            break;
        }
        const float intervalEnd = min(
            opticalSampleEdge(sampleIndex + 1u),
            rayLength);
        const float startTransmittance = opticalTransmittance(
            intervalStart);
        const float endTransmittance = opticalTransmittance(
            intervalEnd);
        const float jitter = intervalJitter(
            viewDirection,
            sampleIndex);
        const float sampledTransmittance = lerp(
            startTransmittance,
            endTransmittance,
            jitter);
        const float eyeDistance = -max(VolumeData.z, 1.0e-4f) * log(
            max(sampledTransmittance, 1.0e-7f));
        if (!finiteValue(eyeDistance))
        {
            continue;
        }
        const float sampledVisibility = sampleNativeWorldShadow(
            eye,
            viewDirection * eyeDistance);
        const float visibility = finiteValue(sampledVisibility) ?
            saturate(sampledVisibility) : 0.0f;
        const float sliceOpticalDepth = max(
            log(max(startTransmittance, 1.0e-7f) /
                max(endTransmittance, 1.0e-7f)),
            0.0f);
        const float3 sliceTransmittance = exp(
            -sliceOpticalDepth * extinctionRatio);
        const float3 sourceRadiance =
            lightColor * visibility * scatteringCoefficient;
        const float3 sliceLighting = sourceRadiance *
            (1.0f.xxx - sliceTransmittance) / totalExtinction;
        const float3 accumulatedTransmittance = exp(
            -accumulatedOpticalDepth * extinctionRatio);
        accumulatedLighting += sliceLighting * accumulatedTransmittance;
        accumulatedOpticalDepth += sliceOpticalDepth;
    }
    return float4(
        max(accumulatedLighting, 0.0f.xxx),
        max(accumulatedOpticalDepth, 0.0f));
}

float4 sampleFroxelAtmosphere(
    float2 packedUv,
    uint eye,
    float rayLength)
{
    const float extinctionDistance = max(VolumeData.z, 1.0e-4f);
    const float terminalTransmittance = exp(
        -VolumeData.x / extinctionDistance);
    const float receiverTransmittance = exp(
        -rayLength / extinctionDistance);
    const float opticalFraction = saturate(
        (1.0f - receiverTransmittance) /
        max(1.0f - terminalTransmittance, 1.0e-7f));

    uint volumeWidth;
    uint volumeHeight;
    uint volumeDepth;
    IntegratedVolume.GetDimensions(
        volumeWidth,
        volumeHeight,
        volumeDepth);
    const float halfVolumeTexelX = 0.5f / (float)volumeWidth;
    const float halfVolumeTexelY = 0.5f / (float)volumeHeight;
    const float eyeMinimumX = eye == 0u ?
        halfVolumeTexelX : 0.5f + halfVolumeTexelX;
    const float eyeMaximumX = eye == 0u ?
        0.5f - halfVolumeTexelX : 1.0f - halfVolumeTexelX;
    const float sliceTexel = rcp((float)volumeDepth);
    const float volumeZ = clamp(
        opticalFraction - sliceTexel * 0.5f,
        sliceTexel * 0.5f,
        1.0f - sliceTexel * 0.5f);
    const float4 volumeValue = IntegratedVolume.SampleLevel(
        VolumeSampler,
        float3(
            clamp(packedUv.x, eyeMinimumX, eyeMaximumX),
            clamp(
                packedUv.y,
                halfVolumeTexelY,
                1.0f - halfVolumeTexelY),
            volumeZ),
        0.0f);
    const float firstSliceScale = saturate(
        opticalFraction / max(sliceTexel, 1.0e-7f));
    return all(isfinite(volumeValue)) ?
        max(volumeValue, 0.0f.xxxx) * firstSliceScale : 0.0f.xxxx;
}

PixelOutput main(PixelInput input)
{
    uint depthWidth;
    uint depthHeight;
    SceneDepth.GetDimensions(depthWidth, depthHeight);
    const uint2 depthCoordinate = min(
        uint2(input.uv * float2(depthWidth, depthHeight)),
        uint2(depthWidth - 1u, depthHeight - 1u));
    const float depth = SceneDepth.Load(int3(depthCoordinate, 0));

    PixelOutput output;
    output.receiverDepth = finiteValue(depth) ? depth : 0.0f;
    output.atmosphere = 0.0f.xxxx;
    if (!finiteValue(depth) || VolumeData.w < 0.5f)
    {
        return output;
    }

    const uint eye = input.uv.x < 0.5f ? 0u : 1u;
    const float3 relativePosition = reconstructNativeRelativePosition(
        input.position.xy * 2.0f,
        eye,
        depth);
    const float reconstructedDistance = length(relativePosition);
    if (!finiteValue3(relativePosition) ||
        !finiteValue(reconstructedDistance) ||
        reconstructedDistance <= 1.0e-4f)
    {
        return output;
    }

    const float rayLength = min(reconstructedDistance, VolumeData.x);
    const float3 viewDirection = relativePosition / reconstructedDistance;
    const float4 detailedAtmosphere = integrateDetailedAtmosphere(
        eye,
        viewDirection,
        rayLength);
    const float4 froxelAtmosphere = sampleFroxelAtmosphere(
        input.uv,
        eye,
        rayLength);
    const float detailWeight = saturate(SamplingParameters.z);
    const float4 hybridAtmosphere = lerp(
        froxelAtmosphere,
        detailedAtmosphere,
        detailWeight);
    output.atmosphere = all(isfinite(hybridAtmosphere)) ?
        max(hybridAtmosphere, 0.0f.xxxx) : 0.0f.xxxx;
    return output;
}
)";

    inline constexpr char blur[] = R"(
Texture2D<float4> InputAtmosphere : register(t0);
Texture2D<float> ReceiverDepth : register(t1);

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

int2 clampCoordinate(int2 coordinate, int2 dimensions, uint eye)
{
    coordinate.y = clamp(coordinate.y, 0, dimensions.y - 1);
    const int halfWidth = dimensions.x >> 1;
    const int minimumX = eye == 0u ? 0 : halfWidth;
    const int maximumX = eye == 0u ?
        halfWidth - 1 : dimensions.x - 1;
    coordinate.x = clamp(coordinate.x, minimumX, maximumX);
    return coordinate;
}

float4 main(PixelInput input) : SV_Target0
{
    uint width;
    uint height;
    InputAtmosphere.GetDimensions(width, height);
    const int2 dimensions = int2(width, height);
    const int2 center = min(
        int2(input.position.xy),
        dimensions - 1);
    const uint eye = center.x < (dimensions.x >> 1) ? 0u : 1u;

#if defined(BLUR_HORIZONTAL)
    const int2 offset6 = int2(6, 0);
    const int2 offset12 = int2(12, 0);
#else
    const int2 offset6 = int2(0, 6);
    const int2 offset12 = int2(0, 12);
#endif

    const int2 minus12 = clampCoordinate(
        center - offset12,
        dimensions,
        eye);
    const int2 minus6 = clampCoordinate(
        center - offset6,
        dimensions,
        eye);
    const int2 plus6 = clampCoordinate(
        center + offset6,
        dimensions,
        eye);
    const int2 plus12 = clampCoordinate(
        center + offset12,
        dimensions,
        eye);

    const float centerDepth = ReceiverDepth.Load(int3(center, 0));
    const float depthDifference = abs(
        centerDepth * 4.0f -
        ReceiverDepth.Load(int3(minus12, 0)) -
        ReceiverDepth.Load(int3(minus6, 0)) -
        ReceiverDepth.Load(int3(plus6, 0)) -
        ReceiverDepth.Load(int3(plus12, 0)));
    const float4 centerAtmosphere = InputAtmosphere.Load(int3(center, 0));
    if (depthDifference > 0.002f)
    {
        return centerAtmosphere;
    }
    return
        InputAtmosphere.Load(int3(minus12, 0)) * 0.178400f +
        InputAtmosphere.Load(int3(minus6, 0)) * 0.210431f +
        centerAtmosphere * 0.222338f +
        InputAtmosphere.Load(int3(plus6, 0)) * 0.210431f +
        InputAtmosphere.Load(int3(plus12, 0)) * 0.178400f;
}
)";

    inline constexpr char temporal[] = R"(
cbuffer TemporalData : register(b0)
{
    float4 CurrentEyeOrigin[2];
    float4 PreviousEyeOrigin[2];
    row_major float4x4 PreviousViewProjection[2];
    float4 TemporalParameters;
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

Texture2D<float4> CurrentAtmosphere : register(t0);
Texture2D<float> CurrentDepth : register(t1);
Texture2D<float4> PreviousAtmosphere : register(t2);
Texture2D<float> PreviousDepth : register(t3);
SamplerState HistorySampler : register(s0);

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

struct PixelOutput
{
    float4 atmosphere : SV_Target0;
    float receiverDepth : SV_Target1;
};

static const float MaximumHdrChannel = 65000.0f;
static const float SkyDepthThreshold = 0.999999f;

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

PixelOutput main(PixelInput input)
{
    uint width;
    uint height;
    CurrentAtmosphere.GetDimensions(width, height);
    const int2 dimensions = int2(width, height);
    const int2 coordinate = min(
        int2(input.position.xy),
        dimensions - 1);
    const uint eye = coordinate.x < (dimensions.x >> 1) ? 0u : 1u;
    const float4 currentAtmosphere = CurrentAtmosphere.Load(
        int3(coordinate, 0));
    const float currentDepth = CurrentDepth.Load(int3(coordinate, 0));

    PixelOutput output;
    output.atmosphere = finiteValue4(currentAtmosphere) ?
        max(currentAtmosphere, 0.0f.xxxx) : 0.0f.xxxx;
    output.receiverDepth = finiteValue(currentDepth) ? currentDepth : 0.0f;
    if (TemporalParameters.x < 0.5f ||
        !finiteValue(currentDepth) ||
        currentDepth >= SkyDepthThreshold)
    {
        return output;
    }

    const float3 currentRelativePosition =
        reconstructNativeRelativePosition(
            input.position.xy * 2.0f,
            eye,
            currentDepth);
    const float3 absoluteWorldPosition =
        currentRelativePosition + CurrentEyeOrigin[eye].xyz;
    const float3 previousRelativePosition =
        absoluteWorldPosition - PreviousEyeOrigin[eye].xyz;
    if (!finiteValue3(currentRelativePosition) ||
        !finiteValue3(previousRelativePosition))
    {
        return output;
    }

    const float4 previousClip = mul(
        float4(previousRelativePosition, 1.0f),
        PreviousViewProjection[eye]);
    if (!finiteValue(previousClip.w) || previousClip.w <= 1.0e-5f)
    {
        return output;
    }
    const float3 previousNdc = previousClip.xyz / previousClip.w;
    if (!finiteValue3(previousNdc))
    {
        return output;
    }
    const float2 previousEyeUv = float2(
        previousNdc.x * 0.5f + 0.5f,
        0.5f - previousNdc.y * 0.5f);
    if (any(previousEyeUv < 0.0f) || any(previousEyeUv > 1.0f))
    {
        return output;
    }

    float2 previousPackedUv = float2(
        ((float)eye + previousEyeUv.x) * 0.5f,
        previousEyeUv.y);
    const float2 halfTexel = 0.5f / float2(width, height);
    const float eyeMinimumX = eye == 0u ?
        halfTexel.x : 0.5f + halfTexel.x;
    const float eyeMaximumX = eye == 0u ?
        0.5f - halfTexel.x : 1.0f - halfTexel.x;
    previousPackedUv = float2(
        clamp(previousPackedUv.x, eyeMinimumX, eyeMaximumX),
        clamp(previousPackedUv.y, halfTexel.y, 1.0f - halfTexel.y));

    const int2 previousCoordinate = min(
        int2(previousPackedUv * float2(width, height)),
        dimensions - 1);
    const float previousDepth = PreviousDepth.Load(
        int3(previousCoordinate, 0));
    const float4 previousAtmosphere = PreviousAtmosphere.SampleLevel(
        HistorySampler,
        previousPackedUv,
        0.0f);
    const float expectedPreviousNativeDepth = previousNdc.z;
    const float storedPreviousNativeDepth =
        nativeDepthFromSubmittedDepth(previousDepth);
    if (!finiteValue(previousDepth) ||
        !finiteValue4(previousAtmosphere) ||
        !finiteValue(expectedPreviousNativeDepth) ||
        !finiteValue(storedPreviousNativeDepth) ||
        previousDepth >= SkyDepthThreshold)
    {
        return output;
    }

    const float depthDifference = abs(
        expectedPreviousNativeDepth - storedPreviousNativeDepth);
    const float depthConfidence = 1.0f - smoothstep(
        TemporalParameters.z,
        TemporalParameters.w,
        depthDifference);
    const float historyContribution =
        saturate(TemporalParameters.y * depthConfidence);
    const float4 resolvedAtmosphere = lerp(
        output.atmosphere,
        previousAtmosphere,
        historyContribution);
    output.atmosphere = float4(
        clamp(
            resolvedAtmosphere.rgb,
            0.0f.xxx,
            MaximumHdrChannel.xxx),
        clamp(resolvedAtmosphere.a, 0.0f, MaximumHdrChannel));
    return output;
}
)";

    inline constexpr char composite[] = R"(
cbuffer ImageSpaceConstants : register(b0)
{
    float4 Reserved0;
    float4 TexelSize;
    float4 CameraParams;
    float4 SunParams;
    float4 GlareColor;
};

cbuffer WorldVolume : register(b1)
{
    float4 CascadeData;
    float4 SunDirection;
    float4 VolumeData;
    float4 AirScatter;
    float4 ForwardScatter;
    float4 BackScatter;
    float4 MediumData;
};

Texture2D<float4> FilteredAtmosphere : register(t0);
Texture2D<float> ReceiverDepth : register(t1);
Texture2D<float> FullDepth : register(t2);
Texture2D<float3> SceneColor : register(t3);

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

int2 clampHalfCoordinate(
    int2 coordinate,
    int2 dimensions,
    uint eye)
{
    coordinate.y = clamp(coordinate.y, 0, dimensions.y - 1);
    const int halfWidth = dimensions.x >> 1;
    const int minimumX = eye == 0u ? 0 : halfWidth;
    const int maximumX = eye == 0u ?
        halfWidth - 1 : dimensions.x - 1;
    coordinate.x = clamp(coordinate.x, minimumX, maximumX);
    return coordinate;
}

float4 main(PixelInput input) : SV_Target0
{
    uint halfWidth;
    uint halfHeight;
    FilteredAtmosphere.GetDimensions(halfWidth, halfHeight);
    uint fullWidth;
    uint fullHeight;
    FullDepth.GetDimensions(fullWidth, fullHeight);

    const int2 fullCoordinate = min(
        int2(input.position.xy),
        int2(fullWidth - 1u, fullHeight - 1u));
    const uint eye = fullCoordinate.x < int(fullWidth >> 1u) ? 0u : 1u;
    const float2 halfPixel = input.position.xy * 0.5f - 0.5f;
    const int2 baseCoordinate = int2(floor(halfPixel));
    const float2 fraction = halfPixel - floor(halfPixel);
    const int2 halfDimensions = int2(halfWidth, halfHeight);
    const int2 coordinates[4] = {
        clampHalfCoordinate(baseCoordinate, halfDimensions, eye),
        clampHalfCoordinate(baseCoordinate + int2(1, 0), halfDimensions, eye),
        clampHalfCoordinate(baseCoordinate + int2(0, 1), halfDimensions, eye),
        clampHalfCoordinate(baseCoordinate + int2(1, 1), halfDimensions, eye)
    };
    const float weights[4] = {
        (1.0f - fraction.x) * (1.0f - fraction.y),
        fraction.x * (1.0f - fraction.y),
        (1.0f - fraction.x) * fraction.y,
        fraction.x * fraction.y
    };

    const float fullReceiverDepth = FullDepth.Load(
        int3(fullCoordinate, 0));
    const float depthScale = max(
        abs(1.0f - fullReceiverDepth),
        1.0e-4f);
    float4 weightedAtmosphere = 0.0f.xxxx;
    float weightSum = 0.0f;
    [unroll]
    for (uint tap = 0u; tap < 4u; ++tap)
    {
        const float tapDepth = ReceiverDepth.Load(
            int3(coordinates[tap], 0));
        const float relativeDifference =
            abs(fullReceiverDepth - tapDepth) / depthScale;
        const float weight = weights[tap] /
            (0.01f + relativeDifference);
        weightedAtmosphere += weight * FilteredAtmosphere.Load(
            int3(coordinates[tap], 0));
        weightSum += weight;
    }
    const float4 atmosphere = weightSum > 1.0e-6f ?
        weightedAtmosphere / weightSum : 0.0f.xxxx;
    const float3 totalExtinction = max(
        AirScatter.rgb + ForwardScatter.rgb + BackScatter.rgb,
        1.0e-7f.xxx);
    const float referenceExtinction = max(MediumData.w, 1.0e-7f);
    const float3 transmittance = exp(
        -max(atmosphere.a, 0.0f) *
            totalExtinction / referenceExtinction);
    const float3 scene = max(
        SceneColor.Load(int3(fullCoordinate, 0)),
        0.0f.xxx);
    const float3 composed =
        scene * saturate(transmittance) +
        max(atmosphere.rgb, 0.0f.xxx);
    return float4(composed, 1.0f);
}
)";
}
