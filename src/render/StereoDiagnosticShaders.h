#pragma once

namespace godrays::render::stereo_diagnostic_shaders
{
    inline constexpr char vertex[] = R"(
struct VertexOutput
{
    float4 position : SV_POSITION;
    float2 atlasUv : TEXCOORD0;
};

VertexOutput main(uint vertexId : SV_VertexID)
{
    const float2 positions[3] = {
        float2(-1.0f, 1.0f),
        float2(3.0f, 1.0f),
        float2(-1.0f, -3.0f)
    };
    const float2 coordinates[3] = {
        float2(0.0f, 0.0f),
        float2(2.0f, 0.0f),
        float2(0.0f, 2.0f)
    };

    VertexOutput output;
    output.position = float4(positions[vertexId], 0.0f, 1.0f);
    output.atlasUv = coordinates[vertexId];
    return output;
}
)";

    inline constexpr char pixel[] = R"(
struct PixelInput
{
    float4 position : SV_POSITION;
    float2 atlasUv : TEXCOORD0;
};

cbuffer Reconstruction : register(b0)
{
    column_major float4x4 inverseComposite[2];
    column_major float4x4 inversePrimary;
    float4 eyeOrigin[2];
    float4 parameters;
};

// These are the exact b2/b8/b12 objects retained from the verified 26,152-byte
// Fallout4VR DFLight packet. Only the native projection branch reads them.
cbuffer NativeDFLight : register(b2)
{
    float4 nativeDFLight[46];
};

cbuffer NativeStereo : register(b8)
{
    float4 nativeStereo[1];
};

cbuffer NativeCamera : register(b12)
{
    float4 nativeCamera[51];
};

Texture2D<float> sceneDepth : register(t0);
Texture2DArray<float> directionalShadow : register(t1);
SamplerState pointClamp : register(s0);
SamplerComparisonState shadowComparison : register(s1);

static const float2 nativeShadowJitter[16] = {
    float2(0.493393f, 0.394269f),
    float2(0.798547f, 0.885922f),
    float2(0.247322f, 0.926450f),
    float2(0.051454f, 0.140782f),
    float2(0.831843f, 0.009552f),
    float2(0.428632f, 0.017151f),
    float2(0.015656f, 0.749779f),
    float2(0.758385f, 0.496170f),
    float2(0.223487f, 0.562151f),
    float2(0.011628f, 0.406995f),
    float2(0.241462f, 0.304636f),
    float2(0.430311f, 0.727226f),
    float2(0.981811f, 0.278359f),
    float2(0.407056f, 0.500534f),
    float2(0.123478f, 0.463546f),
    float2(0.809534f, 0.682272f)
};

float3 projectShadowPosition(
    uint shadowEye,
    uint cascade,
    float3 shadowRelativePosition)
{
    const float4 position = float4(shadowRelativePosition, 1.0f);
    if (shadowEye == 0u) {
        if (cascade == 0u) {
            return float3(
                dot(nativeDFLight[13], position),
                dot(nativeDFLight[14], position),
                dot(nativeDFLight[15], position));
        }
        return float3(
            dot(nativeDFLight[16], position),
            dot(nativeDFLight[17], position),
            dot(nativeDFLight[18], position));
    }
    if (cascade == 0u) {
        return float3(
            dot(nativeDFLight[25], position),
            dot(nativeDFLight[26], position),
            dot(nativeDFLight[27], position));
    }
    return float3(
        dot(nativeDFLight[28], position),
        dot(nativeDFLight[29], position),
        dot(nativeDFLight[30], position));
}

float sampleNativeShadowCascade(
    uint cascade,
    float3 shadowCoordinate)
{
    const float2 depthRange = cascade == 0u ?
        nativeDFLight[38].zw :
        nativeDFLight[39].zw;
    const float receiverBiasScale = cascade == 0u ? 0.275f : 1.0f;
    const float receiverDepth = shadowCoordinate.z -
        receiverBiasScale / (depthRange.y - depthRange.x);
    const float filterRadius = nativeDFLight[37].z * 3.0f;
    float visibility = 0.0f;
    [loop]
    for (uint sampleIndex = 0u; sampleIndex < 16u; ++sampleIndex) {
        const float2 offset =
            (nativeShadowJitter[sampleIndex] - 0.5f) *
            filterRadius * 2.0f;
        visibility += directionalShadow.SampleCmpLevelZero(
            shadowComparison,
            float3(
                shadowCoordinate.xy + offset,
                (float)cascade),
            receiverDepth);
    }
    return visibility * 0.0625f;
}

float worldGridSignal(float3 absoluteWorldPosition)
{
    const float3 gridCoordinate = absoluteWorldPosition / 64.0f;
    const float3 cellDistance = 0.5f - abs(
        frac(gridCoordinate) - 0.5f);
    const float nearestWorldPlane = min(
        cellDistance.x,
        min(cellDistance.y, cellDistance.z));
    const float derivativeWidth = max(
        max(fwidth(gridCoordinate.x), fwidth(gridCoordinate.y)),
        fwidth(gridCoordinate.z));
    return 1.0f - smoothstep(
        derivativeWidth * 0.55f,
        derivativeWidth * 1.75f,
        nearestWorldPlane);
}

float4 main(PixelInput input) : SV_Target
{
    const uint eye = input.atlasUv.x < 0.5f ? 0 : 1;
    const float2 eyeUv = float2(
        frac(input.atlasUv.x * 2.0f),
        input.atlasUv.y);
    const float submittedDepth = sceneDepth.SampleLevel(
        pointClamp,
        input.atlasUv,
        0.0f);
    const bool conventionalDepth = parameters.x < 4.5f;
    const bool submittedSky = conventionalDepth ?
        submittedDepth >= 0.999999f :
        submittedDepth <= 0.000001f;

    const float4 clip = float4(
        eyeUv.x * 2.0f - 1.0f,
        1.0f - eyeUv.y * 2.0f,
        submittedDepth,
        1.0f);
    const float4 relativeHomogeneous = mul(
        inverseComposite[eye],
        clip);
    const float validW = abs(relativeHomogeneous.w) > 1.0e-7f ?
        relativeHomogeneous.w :
        1.0f;
    const float3 relativePosition =
        relativeHomogeneous.xyz / validW;
    const float3 absoluteWorldPosition =
        relativePosition + eyeOrigin[eye].xyz;
    const float worldGrid = worldGridSignal(absoluteWorldPosition);

    // Mode 2 is a temporary runtime isolation probe. It deliberately ignores
    // the DFLight resource, matrices, origins, and eye mapping. If this same-
    // color grid slides under head rotation, the defect is upstream in stereo
    // depth/camera reconstruction or their frame relationship. If it remains
    // attached to geometry, the defect is downstream in DFLight projection.
    if (parameters.w >= 1.5f) {
        if (submittedSky) {
            return float4(0.0f, 0.0f, 0.0f, 0.0f);
        }
        const float3 gridColor = float3(0.15f, 1.0f, 0.25f);
        return float4(
            lerp(gridColor * 0.12f, gridColor, worldGrid),
            lerp(0.08f, 0.62f, worldGrid));
    }

    // Reproduce the exact verified Fallout4VR DFLight reconstruction input.
    // The sampled t3 resource is runtime-proven to be this same atlas depth.
    // Values <= 0.01 use per-eye CB12[40..47]; ordinary values use per-eye
    // CB12[32..39]. CB8[0].x performs the native side-by-side eye remap before
    // those rows reconstruct the camera-relative position.
    const uint shadowEye = eye;
    if (parameters.w <= 0.5f) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    const float2 nativeDepthUv =
        input.position.xy * nativeDFLight[45].xy * nativeDFLight[0].xy;
    const float depth = sceneDepth.SampleLevel(
        pointClamp,
        nativeDepthUv,
        0.0f);
    const bool nativeSky = conventionalDepth ?
        depth >= 0.999999f :
        depth <= 0.000001f;
    if (nativeSky) {
        return float4(0.0f, 0.0f, 0.0f, 0.0f);
    }
    const bool compressedNearDepth = depth <= 0.01f;
    const float nativeDepth = compressedNearDepth ?
        depth * 100.0f :
        depth * 1.01f - 0.01f;
    const float baseClipX =
        input.position.x * nativeDFLight[0].x * 2.0f - 1.0f;
    const float eyeClipOffset = eye == 0u ? 0.5f : -0.5f;
    const float nativeClipX =
        (baseClipX + eyeClipOffset * nativeStereo[0].x) *
        (nativeStereo[0].x + 1.0f);
    const float4 nativeClip = float4(
        nativeClipX,
        1.0f - input.position.y * nativeDFLight[0].y * 2.0f,
        nativeDepth,
        1.0f);
    const uint nativeCameraRow = eye * 4u +
        (compressedNearDepth ? 40u : 32u);
    const float4 shadowHomogeneous = float4(
        dot(nativeCamera[nativeCameraRow + 0u], nativeClip),
        dot(nativeCamera[nativeCameraRow + 1u], nativeClip),
        dot(nativeCamera[nativeCameraRow + 2u], nativeClip),
        dot(nativeCamera[nativeCameraRow + 3u], nativeClip));
    const float shadowW = abs(shadowHomogeneous.w) > 1.0e-7f ?
        shadowHomogeneous.w :
        1.0f;
    const float3 shadowRelativePosition =
        shadowHomogeneous.xyz / shadowW;

    const float splitNear = nativeDFLight[11].x;
    const float splitFar = nativeDFLight[12].x;
    float firstVisibility = 1.0f;
    if (nativeDepth < splitFar) {
        firstVisibility = sampleNativeShadowCascade(
            0u,
            projectShadowPosition(
                shadowEye,
                0u,
                shadowRelativePosition));
    }
    float secondVisibility = 1.0f;
    if (nativeDepth > splitNear) {
        secondVisibility = sampleNativeShadowCascade(
            1u,
            projectShadowPosition(
                shadowEye,
                1u,
                shadowRelativePosition));
    }
    const float blendLinear = saturate(
        (nativeDepth - splitNear) / (splitFar - splitNear));
    const float blend = blendLinear * blendLinear *
        (3.0f - 2.0f * blendLinear);
    const float blendedVisibility = lerp(
        firstVisibility,
        secondVisibility,
        blend);
    const float lit = nativeDepth < splitNear ?
        firstVisibility :
        (nativeDepth > splitFar ? secondVisibility : blendedVisibility);
    const float3 shadowColor = float3(1.0f, 0.18f, 0.05f);
    const float3 litColor = float3(0.15f, 0.95f, 0.35f);
    const float3 shadowClassification = lerp(shadowColor, litColor, lit);
    // Keep the verified directional-shadow result visually isolated. The
    // standalone reconstruction mode above owns the world-grid probe; mixing
    // it here obscures whether the engine's red/green classification is stable.
    return float4(shadowClassification, 0.62f);
}
)";
}
