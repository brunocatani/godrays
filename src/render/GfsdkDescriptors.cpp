#include "render/GfsdkDescriptors.h"

#include <algorithm>
#include <bit>
#include <cmath>
#include <limits>
#include <tuple>

namespace godrays::render
{
    namespace
    {
        constexpr float maximumMagnitude = 1.0e8f;
        constexpr float absoluteTolerance = 1.0e-5f;
        constexpr float relativeTolerance = 1.0e-6f;
        constexpr float mediumUnitScale = 0.0001f;
        constexpr float beginDistanceScale = 1.0f;
        constexpr std::uint32_t directionalLightType = 0u;
        constexpr float directionalLightToEyeDepth = 5000.0f;
        constexpr float directionNormalizationTolerance = 1.0e-4f;
        constexpr float stereoDirectionTolerance = 1.0e-5f;
        constexpr std::uint32_t directionalArrayLayoutBase = 4u;
        constexpr std::uint32_t directionalBaseGridResolution = 64u;
        constexpr std::uint32_t minimumGridDivisor = 1u;
        constexpr std::uint32_t maximumGridDivisor = 8u;
        constexpr float volumeBlendFactor = 1.0f;
        constexpr float godrayShadowBias = 0.0015f;
        constexpr float postProcessMultiScattering = 0.01f;
        constexpr float postProcessHistoryFactor = 0.98f;
        constexpr float postProcessFilterThreshold = 0.01f;
        constexpr float applyBlendFactor = 1.0f;
        constexpr std::uint8_t ignoreSkyFog = 1u;
        struct DirectionalQualitySettings
        {
            float targetRaySize{};
            std::uint32_t upsampleQuality{};
        };
        constexpr std::array<DirectionalQualitySettings, 4>
            directionalQualitySettings{
                DirectionalQualitySettings{ 32.0f, 2u },
                DirectionalQualitySettings{ 32.0f, 2u },
                DirectionalQualitySettings{ 16.0f, 2u },
                DirectionalQualitySettings{ 8.0f, 1u }
            };
        constexpr std::array<float, 16> clipToTextureBias{
            0.5f, 0.0f, 0.0f, 0.0f,
            0.0f, 0.5f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            0.5f, 0.5f, 0.0f, 1.0f
        };
        constexpr std::array<float, 16> textureBiasInverse{
            2.0f, 0.0f, 0.0f, 0.0f,
            0.0f, 2.0f, 0.0f, 0.0f,
            0.0f, 0.0f, 1.0f, 0.0f,
            -1.0f, -1.0f, 0.0f, 1.0f
        };

        struct MatrixComparison
        {
            bool valid{};
            bool withinTolerance{};
            float maximumAbsoluteError{};
            float maximumToleranceRatio{};
        };

        [[nodiscard]] bool finiteValues(
            const float* values,
            std::size_t count) noexcept
        {
            if (!values) {
                return false;
            }
            for (std::size_t index = 0; index < count; ++index) {
                if (!std::isfinite(values[index]) ||
                    std::fabs(values[index]) > maximumMagnitude) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] std::array<float, 16> multiplyMatrices(
            const std::array<float, 16>& left,
            const std::array<float, 16>& right) noexcept
        {
            std::array<float, 16> product{};
            for (std::size_t row = 0; row < 4; ++row) {
                for (std::size_t column = 0; column < 4; ++column) {
                    float value{};
                    for (std::size_t inner = 0; inner < 4; ++inner) {
                        value += left[row * 4 + inner] *
                            right[inner * 4 + column];
                    }
                    product[row * 4 + column] = value;
                }
            }
            return product;
        }

        [[nodiscard]] MatrixComparison compareMatrices(
            const std::array<float, 16>& actual,
            const std::array<float, 16>& expected) noexcept
        {
            MatrixComparison result{
                .valid = true,
                .withinTolerance = true
            };
            for (std::size_t index = 0; index < actual.size(); ++index) {
                const auto error = std::fabs(actual[index] - expected[index]);
                const auto scale = (std::max)(
                    std::fabs(actual[index]),
                    std::fabs(expected[index]));
                const auto tolerance = absoluteTolerance +
                    relativeTolerance * scale;
                if (!std::isfinite(error) ||
                    !std::isfinite(tolerance) ||
                    tolerance <= 0.0f) {
                    return {};
                }
                result.maximumAbsoluteError = (std::max)(
                    result.maximumAbsoluteError,
                    error);
                result.maximumToleranceRatio = (std::max)(
                    result.maximumToleranceRatio,
                    error / tolerance);
                result.withinTolerance = result.withinTolerance &&
                    error <= tolerance;
            }
            return result;
        }

        [[nodiscard]] std::array<float, 16> negativeTranslation(
            const StereoCameraSnapshot& camera,
            std::size_t eye) noexcept
        {
            // Flat 0x1428788D8..0x142878A48 combines [-eyePosition, 1]
            // with the helper's view/basis rows before composing the GFSDK
            // view-projection. Keep this explicit because +0xD0 is the
            // camera-relative product used by FO4VR depth reconstruction.
            std::array<float, 16> translation{
                1.0f, 0.0f, 0.0f, 0.0f,
                0.0f, 1.0f, 0.0f, 0.0f,
                0.0f, 0.0f, 1.0f, 0.0f,
                0.0f, 0.0f, 0.0f, 1.0f
            };
            translation[12] = -camera.origin[eye][0];
            translation[13] = -camera.origin[eye][1];
            translation[14] = -camera.origin[eye][2];
            return translation;
        }
    }

    GfsdkViewerDescPair assembleGfsdkViewerDescs(
        const StereoCameraSnapshot& camera,
        std::uint32_t perEyeWidth,
        std::uint32_t perEyeHeight,
        std::uint32_t stereoTargetWidth,
        std::uint32_t stereoTargetHeight) noexcept
    {
        GfsdkViewerDescPair result{
            .perEyeWidth = perEyeWidth,
            .perEyeHeight = perEyeHeight,
            .stereoTargetWidth = stereoTargetWidth,
            .stereoTargetHeight = stereoTargetHeight
        };
        if (!camera.valid) {
            result.status = GfsdkViewerDescStatus::cameraInvalid;
            return result;
        }
        if (perEyeWidth == 0 || perEyeHeight == 0 ||
            stereoTargetWidth == 0 || stereoTargetHeight == 0) {
            result.status = GfsdkViewerDescStatus::dimensionsUnavailable;
            return result;
        }
        if (perEyeWidth >
                (std::numeric_limits<std::uint32_t>::max)() / 2u ||
            stereoTargetWidth != perEyeWidth * 2u ||
            stereoTargetHeight != perEyeHeight) {
            result.status = GfsdkViewerDescStatus::stereoTargetMismatch;
            return result;
        }

        for (std::size_t eye = 0; eye < result.eyes.size(); ++eye) {
            if (!finiteValues(camera.recordMatrix50[eye].data(), 16) ||
                !finiteValues(camera.recordMatrix90[eye].data(), 16) ||
                !finiteValues(camera.recordMatrixD0[eye].data(), 16) ||
                !finiteValues(camera.origin[eye].data(), 3)) {
                result.status = GfsdkViewerDescStatus::sourceValuesInvalid;
                return result;
            }

            const auto relativeProduct = multiplyMatrices(
                camera.recordMatrix50[eye],
                camera.recordMatrix90[eye]);
            const auto relativeComparison = compareMatrices(
                relativeProduct,
                camera.recordMatrixD0[eye]);
            result.cameraCompositionError[eye] =
                relativeComparison.maximumAbsoluteError;
            result.cameraCompositionToleranceRatio[eye] =
                relativeComparison.maximumToleranceRatio;
            if (!relativeComparison.valid ||
                !relativeComparison.withinTolerance) {
                result.status = GfsdkViewerDescStatus::compositionMismatch;
                return result;
            }

            const auto translation = negativeTranslation(camera, eye);
            const auto absoluteView = multiplyMatrices(
                translation,
                camera.recordMatrix50[eye]);
            const auto absoluteViewProjection = multiplyMatrices(
                absoluteView,
                camera.recordMatrix90[eye]);
            const auto cameraRelativeAbsoluteProduct = multiplyMatrices(
                translation,
                camera.recordMatrixD0[eye]);
            const auto absoluteComparison = compareMatrices(
                absoluteViewProjection,
                cameraRelativeAbsoluteProduct);
            result.absoluteCompositionError[eye] =
                absoluteComparison.maximumAbsoluteError;
            result.absoluteCompositionToleranceRatio[eye] =
                absoluteComparison.maximumToleranceRatio;
            if (!finiteValues(
                    cameraRelativeAbsoluteProduct.data(),
                    cameraRelativeAbsoluteProduct.size())) {
                result.status = GfsdkViewerDescStatus::sourceValuesInvalid;
                return result;
            }

            auto& viewer = result.eyes[eye];
            // Flat camera builder 0x141D22BD0 applies the viewport adjustment
            // to record +0x90 and then recomputes +0xD0. The Godrays caller
            // writes that adjusted projection family to ViewerDesc +0x00.
            viewer.projection = camera.recordMatrix90[eye];
            // FO4VR upload record +0xD0 is the engine-authored per-eye
            // view-projection matrix. The relative comparison above proves
            // its agreement with +0x50 times +0x90 before world translation.
            // Use the direct upload after translation so large world
            // coordinates cannot fail because of multiplication order.
            viewer.viewProjection = cameraRelativeAbsoluteProduct;
            std::copy_n(
                camera.origin[eye].begin(),
                viewer.eyePosition.size(),
                viewer.eyePosition.begin());
            viewer.viewportWidth = perEyeWidth;
            viewer.viewportHeight = perEyeHeight;
        }

        result.status = GfsdkViewerDescStatus::valid;
        result.valid = true;
        return result;
    }

    const char* gfsdkViewerDescStatusName(
        GfsdkViewerDescStatus status) noexcept
    {
        switch (status) {
        case GfsdkViewerDescStatus::valid:
            return "valid";
        case GfsdkViewerDescStatus::cameraInvalid:
            return "camera-invalid";
        case GfsdkViewerDescStatus::dimensionsUnavailable:
            return "dimensions-unavailable";
        case GfsdkViewerDescStatus::stereoTargetMismatch:
            return "stereo-target-mismatch";
        case GfsdkViewerDescStatus::sourceValuesInvalid:
            return "source-values-invalid";
        case GfsdkViewerDescStatus::compositionMismatch:
            return "composition-mismatch";
        default:
            return "unknown";
        }
    }

    GfsdkMediumDescAssembly assembleGfsdkMediumDesc(
        const GodraysDataSnapshot& godraysData) noexcept
    {
        GfsdkMediumDescAssembly result{};
        if (!godraysData.valid) {
            result.status = GfsdkMediumDescStatus::godraysDataInvalid;
            return result;
        }
        if (!finiteValues(
                godraysData.medium.data(),
                godraysData.medium.size()) ||
            !finiteValues(&godraysData.intensity, 1)) {
            result.status = GfsdkMediumDescStatus::sourceValuesInvalid;
            return result;
        }

        // Flat Godrays caller 0x142878BB5..0x142878C32 converts the first
        // nine reconstructed weather/cell values with the exact float at
        // 0x142C4CAF0 (0.0001), then copies both phase terms unchanged.
        // Renderer reset 0x142878490 zeroes the three absorption globals;
        // FO4VR has no separately reconstructed absorption source.
        for (std::size_t component = 0;
             component < result.descriptor.airScatter.size();
             ++component) {
            result.descriptor.airScatter[component] =
                godraysData.medium[component] * mediumUnitScale;
            result.descriptor.forwardScatter[component] =
                godraysData.medium[3 + component] * mediumUnitScale;
            result.descriptor.backScatter[component] =
                godraysData.medium[6 + component] * mediumUnitScale;
        }
        result.descriptor.forwardPhase = godraysData.medium[9];
        result.descriptor.backPhase = godraysData.medium[10];
        result.descriptor.sigmaAbsorption.fill(0.0f);
        result.beginDistanceScale = beginDistanceScale;
        result.sourceIntensity = godraysData.intensity;

        if (!finiteValues(
                result.descriptor.airScatter.data(),
                result.descriptor.airScatter.size()) ||
            !finiteValues(
                result.descriptor.forwardScatter.data(),
                result.descriptor.forwardScatter.size()) ||
            !finiteValues(
                result.descriptor.backScatter.data(),
                result.descriptor.backScatter.size()) ||
            !finiteValues(&result.descriptor.forwardPhase, 1) ||
            !finiteValues(&result.descriptor.backPhase, 1) ||
            !finiteValues(
                result.descriptor.sigmaAbsorption.data(),
                result.descriptor.sigmaAbsorption.size()) ||
            !finiteValues(&result.beginDistanceScale, 1) ||
            !finiteValues(&result.sourceIntensity, 1)) {
            result.status = GfsdkMediumDescStatus::convertedValuesInvalid;
            return result;
        }

        result.status = GfsdkMediumDescStatus::valid;
        result.valid = true;
        return result;
    }

    const char* gfsdkMediumDescStatusName(
        GfsdkMediumDescStatus status) noexcept
    {
        switch (status) {
        case GfsdkMediumDescStatus::valid:
            return "valid";
        case GfsdkMediumDescStatus::godraysDataInvalid:
            return "godrays-data-invalid";
        case GfsdkMediumDescStatus::sourceValuesInvalid:
            return "source-values-invalid";
        case GfsdkMediumDescStatus::convertedValuesInvalid:
            return "converted-values-invalid";
        default:
            return "unknown";
        }
    }

    GfsdkLightDescAssembly assembleGfsdkDirectionalLightDesc(
        const GfsdkDirectionalLightSource& source) noexcept
    {
        GfsdkLightDescAssembly result{};
        if (!source.valid) {
            result.status = GfsdkLightDescStatus::sourceInvalid;
            return result;
        }
        for (const auto& eyeDirection : source.eyeDirection) {
            if (!finiteValues(
                    eyeDirection.data(),
                    eyeDirection.size())) {
                result.status = GfsdkLightDescStatus::sourceValuesInvalid;
                return result;
            }
        }
        if (!finiteValues(source.color.data(), source.color.size()) ||
            std::ranges::any_of(
                source.color,
                [](float component) noexcept { return component < 0.0f; })) {
            result.status = GfsdkLightDescStatus::colorInvalid;
            return result;
        }

        for (std::size_t eye = 0;
             eye < source.eyeDirection.size();
             ++eye) {
            float normSquared{};
            for (const auto component : source.eyeDirection[eye]) {
                normSquared += component * component;
            }
            result.sourceDirectionNorm[eye] = std::sqrt(normSquared);
            if (!std::isfinite(result.sourceDirectionNorm[eye]) ||
                std::fabs(result.sourceDirectionNorm[eye] - 1.0f) >
                    directionNormalizationTolerance) {
                result.status =
                    GfsdkLightDescStatus::sourceDirectionNotNormalized;
                return result;
            }
        }

        float differenceSquared{};
        std::array<float, 3> meanDirection{};
        for (std::size_t component = 0;
             component < meanDirection.size();
             ++component) {
            const auto difference =
                source.eyeDirection[0][component] -
                source.eyeDirection[1][component];
            differenceSquared += difference * difference;
            meanDirection[component] =
                (source.eyeDirection[0][component] +
                    source.eyeDirection[1][component]) *
                0.5f;
        }
        result.eyeDirectionDifference = std::sqrt(differenceSquared);
        if (!std::isfinite(result.eyeDirectionDifference) ||
            result.eyeDirectionDifference > stereoDirectionTolerance) {
            result.status = GfsdkLightDescStatus::stereoDirectionMismatch;
            return result;
        }

        float meanNormSquared{};
        for (const auto component : meanDirection) {
            meanNormSquared += component * component;
        }
        const auto meanNorm = std::sqrt(meanNormSquared);
        if (!std::isfinite(meanNorm) ||
            meanNorm <= std::numeric_limits<float>::epsilon()) {
            result.status = GfsdkLightDescStatus::convertedValuesInvalid;
            return result;
        }

        // Flat Godrays 0x142878FE0 writes directional type zero, copies the
        // cascade-camera direction to +0x50 unchanged, and stores the exact
        // 5000.0f constant at +0x5C. Exact FO4VR DFLight DXBC establishes
        // that the captured per-eye vectors are surface-to-light vectors;
        // GFSDK's directional phase shader applies the required negative dot
        // internally, so the normalized stereo mean must keep the same sign.
        result.descriptor.type = directionalLightType;
        result.descriptor.lightToWorld.fill(0.0f);
        result.descriptor.lightColor = source.color;
        for (std::size_t component = 0;
             component < meanDirection.size();
             ++component) {
            result.descriptor.lightDirection[component] =
                meanDirection[component] / meanNorm;
        }
        result.descriptor.lightToEyeDepth = directionalLightToEyeDepth;
        result.descriptor.typeTail.fill(0.0f);

        float assembledNormSquared{};
        for (const auto component : result.descriptor.lightDirection) {
            assembledNormSquared += component * component;
        }
        result.assembledDirectionNorm = std::sqrt(assembledNormSquared);
        if (!finiteValues(
                result.descriptor.lightToWorld.data(),
                result.descriptor.lightToWorld.size()) ||
            !finiteValues(
                result.descriptor.lightColor.data(),
                result.descriptor.lightColor.size()) ||
            !finiteValues(
                result.descriptor.lightDirection.data(),
                result.descriptor.lightDirection.size()) ||
            !finiteValues(&result.descriptor.lightToEyeDepth, 1) ||
            !finiteValues(
                result.descriptor.typeTail.data(),
                result.descriptor.typeTail.size()) ||
            !std::isfinite(result.assembledDirectionNorm) ||
            std::fabs(result.assembledDirectionNorm - 1.0f) >
                directionNormalizationTolerance) {
            result.status = GfsdkLightDescStatus::convertedValuesInvalid;
            return result;
        }

        result.status = GfsdkLightDescStatus::valid;
        result.valid = true;
        return result;
    }

    const char* gfsdkLightDescStatusName(
        GfsdkLightDescStatus status) noexcept
    {
        switch (status) {
        case GfsdkLightDescStatus::valid:
            return "valid";
        case GfsdkLightDescStatus::sourceInvalid:
            return "source-invalid";
        case GfsdkLightDescStatus::sourceValuesInvalid:
            return "source-values-invalid";
        case GfsdkLightDescStatus::stereoDirectionMismatch:
            return "stereo-direction-mismatch";
        case GfsdkLightDescStatus::sourceDirectionNotNormalized:
            return "source-direction-not-normalized";
        case GfsdkLightDescStatus::colorInvalid:
            return "color-invalid";
        case GfsdkLightDescStatus::convertedValuesInvalid:
            return "converted-values-invalid";
        default:
            return "unknown";
        }
    }

    GfsdkShadowMapDescAssembly assembleGfsdkShadowMapDesc(
        const GfsdkDirectionalShadowSource& source) noexcept
    {
        GfsdkShadowMapDescAssembly result{
            .sourceCascadeMask = source.cascadeMask
        };
        if (!source.valid) {
            result.status = GfsdkShadowMapDescStatus::sourceInvalid;
            return result;
        }
        if (!source.resourceContractValid ||
            source.textureWidth == 0 ||
            source.textureHeight == 0 ||
            source.textureArraySize == 0 ||
            source.firstArraySlice != 0 ||
            source.viewArraySize != source.textureArraySize) {
            result.status =
                GfsdkShadowMapDescStatus::resourceContractInvalid;
            return result;
        }

        constexpr auto descriptorCascadeCapacity =
            std::tuple_size_v<decltype(GfsdkShadowMapDesc::records)>;
        const auto supportedCascadeMask =
            (1u << descriptorCascadeCapacity) - 1u;
        if (source.cascadeMask == 0 ||
            (source.cascadeMask & ~supportedCascadeMask) != 0) {
            result.status = GfsdkShadowMapDescStatus::cascadeMaskInvalid;
            return result;
        }
        result.activeCascadeCount = std::popcount(source.cascadeMask);
        const auto contiguousMask =
            (1u << result.activeCascadeCount) - 1u;
        if (source.cascadeMask != contiguousMask ||
            source.availableCascadeCount < result.activeCascadeCount ||
            source.availableCascadeCount > descriptorCascadeCapacity) {
            result.status = GfsdkShadowMapDescStatus::cascadeMaskInvalid;
            return result;
        }
        if (result.activeCascadeCount > source.textureArraySize ||
            result.activeCascadeCount > source.viewArraySize) {
            result.status = GfsdkShadowMapDescStatus::sliceRangeInvalid;
            return result;
        }

        result.descriptor.layout =
            directionalArrayLayoutBase + result.activeCascadeCount;
        result.descriptor.textureWidth = source.textureWidth;
        result.descriptor.textureHeight = source.textureHeight;
        for (std::size_t cascade = 0;
             cascade < result.activeCascadeCount;
             ++cascade) {
            const auto& textureProjection =
                source.textureProjections[cascade];
            if (!source.projectionPopulated[cascade] ||
                !finiteValues(
                    textureProjection.data(),
                    textureProjection.size()) ||
                std::fabs(textureProjection[3]) > absoluteTolerance ||
                std::fabs(textureProjection[7]) > absoluteTolerance ||
                std::fabs(textureProjection[11]) > absoluteTolerance ||
                std::fabs(textureProjection[15] - 1.0f) >
                    absoluteTolerance) {
                result.status =
                    GfsdkShadowMapDescStatus::cascadeProjectionInvalid;
                return result;
            }

            // FO4VR wrapper 0x14286F4C4..0x14286F5C5 right-multiplies
            // clip space by the fixed normalized texture bias before its
            // four stores at 0x14286F74E..0x14286F799. Flat Godrays
            // 0x142879120..0x14287939A instead supplies the pre-bias clip
            // matrix and a full-slice viewport to each GFSDK array record.
            const auto clipProjection = multiplyMatrices(
                textureProjection,
                textureBiasInverse);
            const auto reconstructedTextureProjection = multiplyMatrices(
                clipProjection,
                clipToTextureBias);
            const auto conversion = compareMatrices(
                reconstructedTextureProjection,
                textureProjection);
            result.conversionError[cascade] =
                conversion.maximumAbsoluteError;
            result.conversionToleranceRatio[cascade] =
                conversion.maximumToleranceRatio;
            if (!conversion.valid ||
                !conversion.withinTolerance ||
                !finiteValues(
                    clipProjection.data(),
                    clipProjection.size())) {
                result.status =
                    GfsdkShadowMapDescStatus::conversionMismatch;
                return result;
            }

            auto& record = result.descriptor.records[cascade];
            record.viewportX = 0;
            record.viewportY = 0;
            record.viewportWidth = source.textureWidth;
            record.viewportHeight = source.textureHeight;
            record.lightProjection = clipProjection;
            record.arrayIndex = static_cast<std::uint32_t>(cascade);
        }

        result.status = GfsdkShadowMapDescStatus::valid;
        result.valid = true;
        return result;
    }

    const char* gfsdkShadowMapDescStatusName(
        GfsdkShadowMapDescStatus status) noexcept
    {
        switch (status) {
        case GfsdkShadowMapDescStatus::valid:
            return "valid";
        case GfsdkShadowMapDescStatus::sourceInvalid:
            return "source-invalid";
        case GfsdkShadowMapDescStatus::resourceContractInvalid:
            return "resource-contract-invalid";
        case GfsdkShadowMapDescStatus::cascadeMaskInvalid:
            return "cascade-mask-invalid";
        case GfsdkShadowMapDescStatus::cascadeProjectionInvalid:
            return "cascade-projection-invalid";
        case GfsdkShadowMapDescStatus::sliceRangeInvalid:
            return "slice-range-invalid";
        case GfsdkShadowMapDescStatus::conversionMismatch:
            return "conversion-mismatch";
        default:
            return "unknown";
        }
    }

    GfsdkDirectionalPassAssembly assembleGfsdkDirectionalPass(
        const GfsdkViewerDescPair& viewers,
        const GfsdkDirectionalPassSource& source) noexcept
    {
        GfsdkDirectionalPassAssembly result{
            .qualityIndex = source.qualityIndex,
            .gridDivisor = source.gridDivisor
        };
        if (!viewers.valid) {
            result.status = GfsdkDirectionalPassStatus::viewerInvalid;
            return result;
        }
        if (!source.valid) {
            result.status = GfsdkDirectionalPassStatus::sourceInvalid;
            return result;
        }
        if (source.qualityIndex >= directionalQualitySettings.size()) {
            result.status =
                GfsdkDirectionalPassStatus::qualityIndexInvalid;
            return result;
        }
        if (source.gridDivisor < minimumGridDivisor ||
            source.gridDivisor > maximumGridDivisor) {
            result.status =
                GfsdkDirectionalPassStatus::gridDivisorInvalid;
            return result;
        }
        if (!finiteValues(&source.intensity, 1) ||
            source.intensity < 0.0f ||
            !finiteValues(source.fogLight.data(), source.fogLight.size()) ||
            std::ranges::any_of(
                source.fogLight,
                [](float component) noexcept { return component < 0.0f; })) {
            result.status =
                GfsdkDirectionalPassStatus::sourceValuesInvalid;
            return result;
        }

        const auto& quality =
            directionalQualitySettings[source.qualityIndex];
        result.volumeBlendFactor = volumeBlendFactor;
        result.targetRaySize = quality.targetRaySize;
        result.gridResolution =
            directionalBaseGridResolution / source.gridDivisor;
        result.shadowBias = godrayShadowBias;
        result.upsampleQuality = quality.upsampleQuality;
        result.applyBlendFactor = applyBlendFactor;

        for (std::size_t eye = 0;
             eye < result.postProcessEyes.size();
             ++eye) {
            if (!finiteValues(
                    viewers.eyes[eye].viewProjection.data(),
                    viewers.eyes[eye].viewProjection.size())) {
                result.status =
                    GfsdkDirectionalPassStatus::sourceValuesInvalid;
                return result;
            }

            auto& descriptor = result.postProcessEyes[eye];
            descriptor.fogLight = source.fogLight;
            descriptor.intensity = source.intensity;
            descriptor.doFog = source.atmosphericFogEnabled ? 1u : 0u;
            descriptor.ignoreSkyFog = ignoreSkyFog;
            descriptor.reserved = 0u;
            descriptor.multiScattering = postProcessMultiScattering;
            descriptor.historyFactor = postProcessHistoryFactor;
            descriptor.filterThreshold = postProcessFilterThreshold;
            descriptor.historyTransform =
                viewers.eyes[eye].viewProjection;

            if (!finiteValues(
                    descriptor.historyTransform.data(),
                    descriptor.historyTransform.size()) ||
                !finiteValues(&descriptor.intensity, 1) ||
                !finiteValues(&descriptor.multiScattering, 1) ||
                !finiteValues(&descriptor.historyFactor, 1) ||
                !finiteValues(&descriptor.filterThreshold, 1)) {
                result.status =
                    GfsdkDirectionalPassStatus::convertedValuesInvalid;
                return result;
            }
        }

        if (!finiteValues(&result.volumeBlendFactor, 1) ||
            !finiteValues(&result.targetRaySize, 1) ||
            result.gridResolution == 0u ||
            !finiteValues(&result.shadowBias, 1) ||
            !finiteValues(&result.applyBlendFactor, 1)) {
            result.status =
                GfsdkDirectionalPassStatus::convertedValuesInvalid;
            return result;
        }

        result.status = GfsdkDirectionalPassStatus::valid;
        result.valid = true;
        return result;
    }

    const char* gfsdkDirectionalPassStatusName(
        GfsdkDirectionalPassStatus status) noexcept
    {
        switch (status) {
        case GfsdkDirectionalPassStatus::valid:
            return "valid";
        case GfsdkDirectionalPassStatus::viewerInvalid:
            return "viewer-invalid";
        case GfsdkDirectionalPassStatus::sourceInvalid:
            return "source-invalid";
        case GfsdkDirectionalPassStatus::qualityIndexInvalid:
            return "quality-index-invalid";
        case GfsdkDirectionalPassStatus::gridDivisorInvalid:
            return "grid-divisor-invalid";
        case GfsdkDirectionalPassStatus::sourceValuesInvalid:
            return "source-values-invalid";
        case GfsdkDirectionalPassStatus::convertedValuesInvalid:
            return "converted-values-invalid";
        default:
            return "unknown";
        }
    }
}
