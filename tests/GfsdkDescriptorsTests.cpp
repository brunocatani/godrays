#include "render/GfsdkDescriptors.h"

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>
#include <cstdint>
#include <limits>

namespace
{
    [[nodiscard]] std::array<float, 16> multiply(
        const std::array<float, 16>& left,
        const std::array<float, 16>& right) noexcept
    {
        std::array<float, 16> result{};
        for (std::size_t row = 0; row < 4; ++row) {
            for (std::size_t column = 0; column < 4; ++column) {
                for (std::size_t inner = 0; inner < 4; ++inner) {
                    result[row * 4 + column] +=
                        left[row * 4 + inner] *
                        right[inner * 4 + column];
                }
            }
        }
        return result;
    }

    [[nodiscard]] bool nearlyEqual(
        float left,
        float right) noexcept
    {
        return std::fabs(left - right) <=
            1.0e-5f + 1.0e-6f * (std::max)(
                std::fabs(left),
                std::fabs(right));
    }

    [[nodiscard]] godrays::render::StereoCameraSnapshot validCamera()
    {
        godrays::render::StereoCameraSnapshot camera{};
        camera.valid = true;
        const std::array<float, 16> view{
            0.0f, 1.0f, 0.0f, 0.0f,
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 0.0f, -1.0f, 0.0f,
            0.0f, 0.0f, 0.0f, 1.0f
        };
        camera.recordMatrix50[0] = view;
        camera.recordMatrix50[1] = view;
        camera.recordMatrix90[0] = {
            2.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 3.0f, 0.0f, 0.0f,
            0.1f, -0.2f, 1.0f, 1.0f,
            0.0f, 0.0f, -0.5f, 0.0f
        };
        camera.recordMatrix90[1] = camera.recordMatrix90[0];
        camera.recordMatrix90[1][8] = -0.1f;
        camera.recordMatrixD0[0] = multiply(
            camera.recordMatrix50[0],
            camera.recordMatrix90[0]);
        camera.recordMatrixD0[1] = multiply(
            camera.recordMatrix50[1],
            camera.recordMatrix90[1]);
        camera.origin[0] = { 10.0f, 20.0f, 30.0f, 0.0f };
        camera.origin[1] = { -4.0f, 5.0f, 6.0f, 0.0f };
        return camera;
    }
}

int main()
{
    using namespace godrays::render;

    const auto camera = validCamera();
    const auto descriptors = assembleGfsdkViewerDescs(
        camera,
        100,
        50,
        200,
        50);
    if (!descriptors.valid ||
        descriptors.status != GfsdkViewerDescStatus::valid) {
        return 1;
    }
    for (std::size_t eye = 0; eye < descriptors.eyes.size(); ++eye) {
        const auto& viewer = descriptors.eyes[eye];
        if (viewer.projection != camera.recordMatrix90[eye] ||
            viewer.viewportWidth != 100 ||
            viewer.viewportHeight != 50 ||
            viewer.eyePosition[0] != camera.origin[eye][0] ||
            viewer.eyePosition[1] != camera.origin[eye][1] ||
            viewer.eyePosition[2] != camera.origin[eye][2]) {
            return 2;
        }

        std::array<float, 16> translation{
            1.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 1.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            -camera.origin[eye][0],
            -camera.origin[eye][1],
            -camera.origin[eye][2],
            1.0f
        };
        const auto expected = multiply(
            multiply(translation, camera.recordMatrix50[eye]),
            camera.recordMatrix90[eye]);
        for (std::size_t index = 0; index < expected.size(); ++index) {
            if (!nearlyEqual(viewer.viewProjection[index], expected[index])) {
                return 3;
            }
        }
    }

    auto invalidCamera = camera;
    invalidCamera.valid = false;
    if (assembleGfsdkViewerDescs(
            invalidCamera,
            100,
            50,
            200,
            50).status != GfsdkViewerDescStatus::cameraInvalid) {
        return 4;
    }
    if (assembleGfsdkViewerDescs(
            camera,
            100,
            50,
            100,
            50).status != GfsdkViewerDescStatus::stereoTargetMismatch) {
        return 5;
    }

    auto mismatchedCamera = camera;
    mismatchedCamera.recordMatrixD0[0][0] += 1.0f;
    if (assembleGfsdkViewerDescs(
            mismatchedCamera,
            100,
            50,
            200,
            50).status != GfsdkViewerDescStatus::compositionMismatch) {
        return 6;
    }

    auto nonfiniteCamera = camera;
    nonfiniteCamera.origin[1][1] =
        (std::numeric_limits<float>::infinity)();
    if (assembleGfsdkViewerDescs(
            nonfiniteCamera,
            100,
            50,
            200,
            50).status != GfsdkViewerDescStatus::sourceValuesInvalid) {
        return 7;
    }

    GodraysDataSnapshot godraysData{};
    godraysData.valid = true;
    godraysData.medium = {
        10000.0f,
        20000.0f,
        30000.0f,
        40000.0f,
        50000.0f,
        60000.0f,
        70000.0f,
        80000.0f,
        90000.0f,
        -0.25f,
        0.25f
    };
    godraysData.intensity = 0.18f;
    const auto medium = assembleGfsdkMediumDesc(godraysData);
    if (!medium.valid ||
        medium.status != GfsdkMediumDescStatus::valid) {
        return 8;
    }
    const std::array<float, 3> expectedAir{ 1.0f, 2.0f, 3.0f };
    const std::array<float, 3> expectedForward{ 4.0f, 5.0f, 6.0f };
    const std::array<float, 3> expectedBack{ 7.0f, 8.0f, 9.0f };
    for (std::size_t component = 0; component < 3; ++component) {
        if (!nearlyEqual(
                medium.descriptor.airScatter[component],
                expectedAir[component]) ||
            !nearlyEqual(
                medium.descriptor.forwardScatter[component],
                expectedForward[component]) ||
            !nearlyEqual(
                medium.descriptor.backScatter[component],
                expectedBack[component]) ||
            medium.descriptor.sigmaAbsorption[component] != 0.0f) {
            return 9;
        }
    }
    if (medium.descriptor.forwardPhase != -0.25f ||
        medium.descriptor.backPhase != 0.25f ||
        medium.beginDistanceScale != 1.0f ||
        medium.sourceIntensity != godraysData.intensity) {
        return 10;
    }

    auto invalidGodraysData = godraysData;
    invalidGodraysData.valid = false;
    if (assembleGfsdkMediumDesc(invalidGodraysData).status !=
        GfsdkMediumDescStatus::godraysDataInvalid) {
        return 11;
    }

    auto nonfiniteGodraysData = godraysData;
    nonfiniteGodraysData.medium[4] =
        (std::numeric_limits<float>::quiet_NaN)();
    if (assembleGfsdkMediumDesc(nonfiniteGodraysData).status !=
        GfsdkMediumDescStatus::sourceValuesInvalid) {
        return 12;
    }

    auto nonfiniteIntensity = godraysData;
    nonfiniteIntensity.intensity =
        (std::numeric_limits<float>::infinity)();
    if (assembleGfsdkMediumDesc(nonfiniteIntensity).status !=
        GfsdkMediumDescStatus::sourceValuesInvalid) {
        return 13;
    }

    GfsdkDirectionalPassSource passSource{
        .valid = true,
        .qualityIndex = 3u,
        .gridDivisor = 1u,
        .intensity = godraysData.intensity,
        .fogLight = { 2.0f, 3.0f, 4.0f },
        .atmosphericFogEnabled = false
    };
    const auto directionalPass =
        assembleGfsdkDirectionalPass(descriptors, passSource);
    if (!directionalPass.valid ||
        directionalPass.status != GfsdkDirectionalPassStatus::valid ||
        directionalPass.qualityIndex != 3u ||
        directionalPass.gridDivisor != 1u ||
        directionalPass.volumeBlendFactor != 1.0f ||
        directionalPass.targetRaySize != 8.0f ||
        directionalPass.gridResolution != 64u ||
        directionalPass.shadowBias != 0.0015f ||
        directionalPass.upsampleQuality != 1u ||
        directionalPass.applyBlendFactor != 1.0f) {
        return 40;
    }
    for (std::size_t eye = 0;
         eye < directionalPass.postProcessEyes.size();
         ++eye) {
        const auto& postProcess = directionalPass.postProcessEyes[eye];
        if (postProcess.fogLight != passSource.fogLight ||
            postProcess.intensity != passSource.intensity ||
            postProcess.doFog != 0u ||
            postProcess.ignoreSkyFog != 1u ||
            postProcess.reserved != 0u ||
            postProcess.multiScattering != 0.01f ||
            postProcess.historyFactor != 0.98f ||
            postProcess.filterThreshold != 0.01f ||
            postProcess.historyTransform !=
                descriptors.eyes[eye].viewProjection) {
            return 41;
        }
    }

    auto dividedPassSource = passSource;
    dividedPassSource.qualityIndex = 0u;
    dividedPassSource.gridDivisor = 8u;
    dividedPassSource.atmosphericFogEnabled = true;
    const auto dividedPass =
        assembleGfsdkDirectionalPass(descriptors, dividedPassSource);
    if (!dividedPass.valid ||
        dividedPass.targetRaySize != 32.0f ||
        dividedPass.gridResolution != 8u ||
        dividedPass.upsampleQuality != 2u ||
        dividedPass.postProcessEyes[0].doFog != 1u) {
        return 42;
    }

    auto invalidPassSource = passSource;
    invalidPassSource.valid = false;
    if (assembleGfsdkDirectionalPass(descriptors, invalidPassSource).status !=
        GfsdkDirectionalPassStatus::sourceInvalid) {
        return 43;
    }
    invalidPassSource = passSource;
    invalidPassSource.qualityIndex = 4u;
    if (assembleGfsdkDirectionalPass(descriptors, invalidPassSource).status !=
        GfsdkDirectionalPassStatus::qualityIndexInvalid) {
        return 44;
    }
    invalidPassSource = passSource;
    invalidPassSource.gridDivisor = 0u;
    if (assembleGfsdkDirectionalPass(descriptors, invalidPassSource).status !=
        GfsdkDirectionalPassStatus::gridDivisorInvalid) {
        return 45;
    }
    invalidPassSource = passSource;
    invalidPassSource.intensity = -1.0f;
    if (assembleGfsdkDirectionalPass(descriptors, invalidPassSource).status !=
        GfsdkDirectionalPassStatus::sourceValuesInvalid) {
        return 46;
    }

    GfsdkDirectionalLightSource lightSource{};
    lightSource.valid = true;
    lightSource.eyeDirection[0] = { 0.0f, 0.6f, 0.8f };
    lightSource.eyeDirection[1] = lightSource.eyeDirection[0];
    lightSource.color = { 2.0f, 3.0f, 4.0f };
    const auto lightDescriptor =
        assembleGfsdkDirectionalLightDesc(lightSource);
    if (!lightDescriptor.valid ||
        lightDescriptor.status != GfsdkLightDescStatus::valid ||
        lightDescriptor.descriptor.type != 0 ||
        lightDescriptor.descriptor.lightColor != lightSource.color ||
        lightDescriptor.descriptor.lightToEyeDepth != 5000.0f ||
        !nearlyEqual(lightDescriptor.sourceDirectionNorm[0], 1.0f) ||
        !nearlyEqual(lightDescriptor.sourceDirectionNorm[1], 1.0f) ||
        lightDescriptor.eyeDirectionDifference != 0.0f ||
        !nearlyEqual(lightDescriptor.assembledDirectionNorm, 1.0f)) {
        return 30;
    }
    for (std::size_t component = 0; component < 3; ++component) {
        if (!nearlyEqual(
                lightDescriptor.descriptor.lightDirection[component],
                lightSource.eyeDirection[0][component])) {
            return 31;
        }
    }
    if (std::ranges::any_of(
            lightDescriptor.descriptor.lightToWorld,
            [](float value) noexcept { return value != 0.0f; }) ||
        std::ranges::any_of(
            lightDescriptor.descriptor.typeTail,
            [](float value) noexcept { return value != 0.0f; })) {
        return 32;
    }

    auto invalidLightSource = lightSource;
    invalidLightSource.valid = false;
    if (assembleGfsdkDirectionalLightDesc(invalidLightSource).status !=
        GfsdkLightDescStatus::sourceInvalid) {
        return 33;
    }

    auto nonfiniteLightSource = lightSource;
    nonfiniteLightSource.eyeDirection[0][1] =
        (std::numeric_limits<float>::quiet_NaN)();
    if (assembleGfsdkDirectionalLightDesc(nonfiniteLightSource).status !=
        GfsdkLightDescStatus::sourceValuesInvalid) {
        return 34;
    }

    auto mismatchedLightSource = lightSource;
    mismatchedLightSource.eyeDirection[1] = { 0.0f, -0.6f, 0.8f };
    if (assembleGfsdkDirectionalLightDesc(mismatchedLightSource).status !=
        GfsdkLightDescStatus::stereoDirectionMismatch) {
        return 35;
    }

    auto nonnormalizedLightSource = lightSource;
    nonnormalizedLightSource.eyeDirection[0] = { 0.0f, 6.0f, 8.0f };
    nonnormalizedLightSource.eyeDirection[1] =
        nonnormalizedLightSource.eyeDirection[0];
    if (assembleGfsdkDirectionalLightDesc(nonnormalizedLightSource).status !=
        GfsdkLightDescStatus::sourceDirectionNotNormalized) {
        return 36;
    }

    auto invalidColorSource = lightSource;
    invalidColorSource.color[1] = -1.0f;
    if (assembleGfsdkDirectionalLightDesc(invalidColorSource).status !=
        GfsdkLightDescStatus::colorInvalid) {
        return 37;
    }

    GfsdkDirectionalShadowSource shadowSource{};
    shadowSource.valid = true;
    shadowSource.resourceContractValid = true;
    shadowSource.textureWidth = 8192;
    shadowSource.textureHeight = 8192;
    shadowSource.textureArraySize = 4;
    shadowSource.firstArraySlice = 0;
    shadowSource.viewArraySize = 4;
    shadowSource.cascadeMask = 0x3;
    shadowSource.availableCascadeCount = 4;
    constexpr std::array<float, 16> textureBias{
        0.5f, 0.0f, 0.0f, 0.0f,
        0.0f, 0.5f, 0.0f, 0.0f,
        0.0f, 0.0f, 1.0f, 0.0f,
        0.5f, 0.5f, 0.0f, 1.0f
    };
    const std::array<std::array<float, 16>, 2> clipProjections{
        std::array<float, 16>{
            0.0001f, 0.0f, 0.0f, 0.0f,
            0.0f, -0.0002f, 0.0f, 0.0f,
            0.0f, 0.0f, -0.0003f, 0.0f,
            -0.2f, 0.3f, 0.8f, 1.0f
        },
        std::array<float, 16>{
            0.0004f, 0.0f, 0.0f, 0.0f,
            0.0f, -0.0005f, 0.0f, 0.0f,
            0.0f, 0.0f, -0.0006f, 0.0f,
            0.1f, -0.4f, 0.7f, 1.0f
        }
    };
    for (std::size_t cascade = 0;
         cascade < clipProjections.size();
         ++cascade) {
        shadowSource.projectionPopulated[cascade] = true;
        shadowSource.textureProjections[cascade] = multiply(
            clipProjections[cascade],
            textureBias);
    }
    const auto shadowDescriptor =
        assembleGfsdkShadowMapDesc(shadowSource);
    if (!shadowDescriptor.valid ||
        shadowDescriptor.status != GfsdkShadowMapDescStatus::valid ||
        shadowDescriptor.descriptor.layout != 6 ||
        shadowDescriptor.descriptor.textureWidth != 8192 ||
        shadowDescriptor.descriptor.textureHeight != 8192 ||
        shadowDescriptor.activeCascadeCount != 2) {
        return 14;
    }
    for (std::size_t cascade = 0;
         cascade < clipProjections.size();
         ++cascade) {
        const auto& record = shadowDescriptor.descriptor.records[cascade];
        if (record.viewportX != 0 ||
            record.viewportY != 0 ||
            record.viewportWidth != 8192 ||
            record.viewportHeight != 8192 ||
            record.arrayIndex != cascade) {
            return 15;
        }
        for (std::size_t component = 0;
             component < record.lightProjection.size();
             ++component) {
            if (!nearlyEqual(
                    record.lightProjection[component],
                    clipProjections[cascade][component])) {
                return 16;
            }
        }
    }
    if (shadowDescriptor.descriptor.records[2].viewportWidth != 0 ||
        shadowDescriptor.descriptor.records[2].arrayIndex != 0 ||
        shadowDescriptor.descriptor.records[3].viewportWidth != 0 ||
        shadowDescriptor.descriptor.records[3].arrayIndex != 0) {
        return 17;
    }

    auto discontinuousShadowSource = shadowSource;
    discontinuousShadowSource.cascadeMask = 0x5;
    if (assembleGfsdkShadowMapDesc(discontinuousShadowSource).status !=
        GfsdkShadowMapDescStatus::cascadeMaskInvalid) {
        return 18;
    }

    auto invalidProjectionSource = shadowSource;
    invalidProjectionSource.projectionPopulated[1] = false;
    if (assembleGfsdkShadowMapDesc(invalidProjectionSource).status !=
        GfsdkShadowMapDescStatus::cascadeProjectionInvalid) {
        return 19;
    }

    auto invalidSliceSource = shadowSource;
    invalidSliceSource.textureArraySize = 1;
    invalidSliceSource.viewArraySize = 1;
    if (assembleGfsdkShadowMapDesc(invalidSliceSource).status !=
        GfsdkShadowMapDescStatus::sliceRangeInvalid) {
        return 20;
    }

    auto invalidResourceSource = shadowSource;
    invalidResourceSource.firstArraySlice = 1;
    if (assembleGfsdkShadowMapDesc(invalidResourceSource).status !=
        GfsdkShadowMapDescStatus::resourceContractInvalid) {
        return 21;
    }
    return 0;
}
