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

    inline constexpr char blur[] = R"(
Texture2D<float> InputGlare : register(t0);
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

float main(PixelInput input) : SV_Target0
{
    uint width;
    uint height;
    InputGlare.GetDimensions(width, height);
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
    const float centerGlare = InputGlare.Load(int3(center, 0));
    if (depthDifference > 0.002f)
    {
        return centerGlare;
    }
    return
        InputGlare.Load(int3(minus12, 0)) * 0.178400f +
        InputGlare.Load(int3(minus6, 0)) * 0.210431f +
        centerGlare * 0.222338f +
        InputGlare.Load(int3(plus6, 0)) * 0.210431f +
        InputGlare.Load(int3(plus12, 0)) * 0.178400f;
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

Texture2D<float> CurrentGlare : register(t0);
Texture2D<float> CurrentDepth : register(t1);
Texture2D<float> PreviousGlare : register(t2);
Texture2D<float> PreviousDepth : register(t3);
SamplerState HistorySampler : register(s0);

struct PixelInput
{
    float4 position : SV_POSITION;
    float2 uv : TEXCOORD0;
};

struct PixelOutput
{
    float glare : SV_Target0;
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
    CurrentGlare.GetDimensions(width, height);
    const int2 dimensions = int2(width, height);
    const int2 coordinate = min(
        int2(input.position.xy),
        dimensions - 1);
    const uint eye = coordinate.x < (dimensions.x >> 1) ? 0u : 1u;
    const float currentGlare = CurrentGlare.Load(int3(coordinate, 0));
    const float currentDepth = CurrentDepth.Load(int3(coordinate, 0));

    PixelOutput output;
    output.glare = finiteValue(currentGlare) ? currentGlare : 0.0f;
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
    const float previousGlare = PreviousGlare.SampleLevel(
        HistorySampler,
        previousPackedUv,
        0.0f);
    const float expectedPreviousNativeDepth = previousNdc.z;
    const float storedPreviousNativeDepth =
        nativeDepthFromSubmittedDepth(previousDepth);
    if (!finiteValue(previousDepth) ||
        !finiteValue(previousGlare) ||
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
    output.glare = clamp(
        lerp(output.glare, previousGlare, historyContribution),
        0.0f,
        MaximumHdrChannel);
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

Texture2D<float> FilteredGlare : register(t0);
Texture2D<float> ReceiverDepth : register(t1);
Texture2D<float> FullDepth : register(t2);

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
    FilteredGlare.GetDimensions(halfWidth, halfHeight);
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
    float weightedGlare = 0.0f;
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
        weightedGlare += weight * FilteredGlare.Load(
            int3(coordinates[tap], 0));
        weightSum += weight;
    }
    const float glare = weightSum > 1.0e-6f ?
        weightedGlare / weightSum : 0.0f;
    const float3 volumeColor = max(GlareColor.xyz, 0.0f);
    const float volumeIntensity = max(SunParams.z, 0.0f) * 0.2f;
    return float4(
        glare * volumeColor * volumeIntensity,
        0.0f);
}
)";
}
