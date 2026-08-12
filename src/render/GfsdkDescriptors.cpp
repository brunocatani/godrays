#include "render/GfsdkDescriptors.h"

#include <algorithm>
#include <cmath>
#include <limits>

namespace godrays::render
{
    namespace
    {
        constexpr float maximumMagnitude = 1.0e8f;
        constexpr float absoluteTolerance = 1.0e-5f;
        constexpr float relativeTolerance = 1.0e-6f;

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
            if (!absoluteComparison.valid ||
                !absoluteComparison.withinTolerance ||
                !finiteValues(absoluteViewProjection.data(), 16)) {
                result.status =
                    GfsdkViewerDescStatus::absoluteCompositionMismatch;
                return result;
            }

            auto& viewer = result.eyes[eye];
            // Flat camera builder 0x141D22BD0 applies the viewport adjustment
            // to record +0x90 and then recomputes +0xD0. The Godrays caller
            // writes that adjusted projection family to ViewerDesc +0x00.
            viewer.projection = camera.recordMatrix90[eye];
            viewer.viewProjection = absoluteViewProjection;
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
        case GfsdkViewerDescStatus::absoluteCompositionMismatch:
            return "absolute-composition-mismatch";
        default:
            return "unknown";
        }
    }
}
