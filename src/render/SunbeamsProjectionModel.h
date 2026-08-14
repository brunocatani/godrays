#pragma once

#include <algorithm>
#include <array>
#include <cmath>
#include <cstddef>

namespace godrays::render
{
    struct SunbeamsProjectionEye final
    {
        std::array<float, 3> origin{};
        std::array<float, 16> view{};
        std::array<float, 16> projection{};
    };

    struct SunbeamsProjectionInput final
    {
        std::array<float, 3> worldPosition{};
        std::array<SunbeamsProjectionEye, 2> eyes{};
        std::array<float, 2> rearLineReference{};
        bool rearLineReferenceValid{};
    };

    struct SunbeamsProjectionResult final
    {
        bool valid{};
        bool rearFacing{};
        bool lineReferenceValid{};
        std::array<bool, 2> negativeProjectiveW{};
        float sharedProjectiveW{};
        std::array<float, 3> stereoCenterOrigin{};
        std::array<float, 3> sourceWorldDirection{};
        std::array<float, 2> stableLineDirection{};
        std::array<float, 2> eyeProjectiveW{};
        std::array<std::array<float, 2>, 2> eyeLocalUv{};
        std::array<float, 2> publishedLocalUv{};
    };

    namespace sunbeams_projection_model
    {
        inline constexpr float minimumProjectionDenominator = 1.0e-4f;
        inline constexpr float minimumRearComponentOffset = 1.5f;
        inline constexpr float maximumProjectionOffset = 8.0f;
        inline constexpr float minimumWorldDirectionMagnitude = 1.0e-5f;
        inline constexpr float minimumLineDirectionMagnitude = 1.0e-5f;
        inline constexpr float maximumInputMagnitude = 1.0e8f;
        inline constexpr float homogeneousDirectionW = 0.0f;

        [[nodiscard]] inline bool finiteValues(
            const float* values,
            const std::size_t count) noexcept
        {
            if (!values) {
                return false;
            }
            for (std::size_t index = 0; index < count; ++index) {
                if (!std::isfinite(values[index]) ||
                    std::fabs(values[index]) > maximumInputMagnitude) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] inline bool normalizeLineDirection(
            const std::array<float, 2>& candidate,
            std::array<float, 2>& output) noexcept
        {
            const auto magnitude = std::hypot(candidate[0], candidate[1]);
            if (!std::isfinite(magnitude) ||
                magnitude < minimumLineDirectionMagnitude) {
                output = {};
                return false;
            }
            output = {
                candidate[0] / magnitude,
                candidate[1] / magnitude
            };
            return true;
        }

        [[nodiscard]] inline std::array<float, 4> transformRowVector(
            const std::array<float, 4>& vector,
            const std::array<float, 16>& matrix) noexcept
        {
            std::array<float, 4> result{};
            for (std::size_t column = 0; column < 4; ++column) {
                for (std::size_t row = 0; row < 4; ++row) {
                    result[column] +=
                        vector[row] * matrix[row * 4 + column];
                }
            }
            return result;
        }

        [[nodiscard]] inline SunbeamsProjectionResult project(
            const SunbeamsProjectionInput& input) noexcept
        {
            SunbeamsProjectionResult result;
            if (!finiteValues(
                    input.worldPosition.data(),
                    input.worldPosition.size()) ||
                (input.rearLineReferenceValid &&
                    !finiteValues(
                        input.rearLineReference.data(),
                        input.rearLineReference.size()))) {
                return result;
            }

            for (const auto& eye : input.eyes) {
                if (!finiteValues(eye.origin.data(), eye.origin.size()) ||
                    !finiteValues(eye.view.data(), eye.view.size()) ||
                    !finiteValues(
                        eye.projection.data(),
                        eye.projection.size())) {
                    return {};
                }
            }

            for (std::size_t component = 0;
                 component < result.stereoCenterOrigin.size();
                 ++component) {
                result.stereoCenterOrigin[component] =
                    (input.eyes[0].origin[component] +
                        input.eyes[1].origin[component]) *
                    0.5f;
                result.sourceWorldDirection[component] =
                    input.worldPosition[component] -
                    result.stereoCenterOrigin[component];
            }

            const auto directionMagnitude = std::hypot(
                result.sourceWorldDirection[0],
                result.sourceWorldDirection[1],
                result.sourceWorldDirection[2]);
            if (!std::isfinite(directionMagnitude) ||
                directionMagnitude < minimumWorldDirectionMagnitude) {
                return {};
            }
            for (auto& component : result.sourceWorldDirection) {
                component /= directionMagnitude;
            }

            const std::array<float, 4> worldDirection{
                result.sourceWorldDirection[0],
                result.sourceWorldDirection[1],
                result.sourceWorldDirection[2],
                homogeneousDirectionW
            };
            std::array<std::array<float, 4>, 2> clipPositions{};
            for (std::size_t eyeIndex = 0;
                 eyeIndex < input.eyes.size();
                 ++eyeIndex) {
                const auto& eye = input.eyes[eyeIndex];
                const auto viewDirection = transformRowVector(
                    worldDirection,
                    eye.view);
                clipPositions[eyeIndex] = transformRowVector(
                    viewDirection,
                    eye.projection);
                if (!finiteValues(
                        clipPositions[eyeIndex].data(),
                        clipPositions[eyeIndex].size())) {
                    return {};
                }
                result.eyeProjectiveW[eyeIndex] =
                    clipPositions[eyeIndex][3];
                result.negativeProjectiveW[eyeIndex] =
                    std::signbit(clipPositions[eyeIndex][3]);
            }

            result.sharedProjectiveW =
                (result.eyeProjectiveW[0] +
                    result.eyeProjectiveW[1]) *
                0.5f;
            result.rearFacing = result.sharedProjectiveW < 0.0f;
            if (result.rearFacing) {
                const std::array<float, 2> candidate{
                    (clipPositions[0][0] + clipPositions[1][0]) * 0.5f,
                    (clipPositions[0][1] + clipPositions[1][1]) * 0.5f
                };
                std::array<float, 2> candidateDirection{};
                auto candidateValid = normalizeLineDirection(
                    candidate,
                    candidateDirection);
                std::array<float, 2> referenceDirection{};
                const auto referenceValid =
                    input.rearLineReferenceValid &&
                    normalizeLineDirection(
                        input.rearLineReference,
                        referenceDirection);
                if (!candidateValid) {
                    candidateDirection = referenceValid ?
                        referenceDirection :
                        std::array<float, 2>{ 1.0f, 0.0f };
                    candidateValid = true;
                } else if (referenceValid) {
                    const auto candidateDotReference =
                        candidateDirection[0] * referenceDirection[0] +
                        candidateDirection[1] * referenceDirection[1];
                    if (candidateDotReference < 0.0f) {
                        candidateDirection[0] = -candidateDirection[0];
                        candidateDirection[1] = -candidateDirection[1];
                    }
                }

                result.stableLineDirection = candidateDirection;
                result.lineReferenceValid = candidateValid;
                const auto maximumDirectionComponent = (std::max)(
                    std::fabs(candidateDirection[0]),
                    std::fabs(candidateDirection[1]));
                const auto rearScale = minimumRearComponentOffset /
                    maximumDirectionComponent;
                const std::array<float, 2> rearOffset{
                    candidateDirection[0] * rearScale,
                    candidateDirection[1] * rearScale
                };
                for (std::size_t eyeIndex = 0;
                     eyeIndex < result.eyeLocalUv.size();
                     ++eyeIndex) {
                    result.eyeLocalUv[eyeIndex] = {
                        0.5f + rearOffset[0],
                        0.5f + rearOffset[1]
                    };
                }
                result.publishedLocalUv = result.eyeLocalUv[0];
            } else {
                std::array<float, 2> accumulatedLineDirection{};
                for (std::size_t eyeIndex = 0;
                     eyeIndex < input.eyes.size();
                     ++eyeIndex) {
                    const auto& clipPosition = clipPositions[eyeIndex];
                    const auto denominator = (std::max)(
                        std::fabs(clipPosition[3]),
                        minimumProjectionDenominator);
                    std::array<float, 2> offset{
                        0.5f * clipPosition[0] / denominator,
                        0.5f * clipPosition[1] / denominator
                    };
                    if (!finiteValues(offset.data(), offset.size())) {
                        return {};
                    }

                    const auto maximumComponent = (std::max)(
                        std::fabs(offset[0]),
                        std::fabs(offset[1]));
                    if (maximumComponent > maximumProjectionOffset) {
                        const auto scale = maximumProjectionOffset /
                            maximumComponent;
                        offset[0] *= scale;
                        offset[1] *= scale;
                    }

                    result.eyeLocalUv[eyeIndex] = {
                        0.5f + offset[0],
                        0.5f + offset[1]
                    };
                    result.publishedLocalUv[0] +=
                        result.eyeLocalUv[eyeIndex][0] * 0.5f;
                    result.publishedLocalUv[1] +=
                        result.eyeLocalUv[eyeIndex][1] * 0.5f;
                    std::array<float, 2> eyeLineDirection{};
                    if (normalizeLineDirection(
                            offset,
                            eyeLineDirection)) {
                        accumulatedLineDirection[0] +=
                            eyeLineDirection[0];
                        accumulatedLineDirection[1] +=
                            eyeLineDirection[1];
                    }
                }
                result.lineReferenceValid = normalizeLineDirection(
                    accumulatedLineDirection,
                    result.stableLineDirection);
            }

            result.valid = finiteValues(
                result.publishedLocalUv.data(),
                result.publishedLocalUv.size());
            return result;
        }
    }
}
