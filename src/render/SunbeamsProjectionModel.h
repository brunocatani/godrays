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
        std::array<float, 2> behindCameraFallbackDirection{ 1.0f, 0.0f };
        bool behindCameraFallbackValid{};
    };

    struct SunbeamsProjectionResult final
    {
        bool valid{};
        bool behindCamera{};
        std::array<std::array<float, 2>, 2> eyeLocalUv{};
        std::array<float, 2> publishedLocalUv{};
        std::array<float, 2> stableDirection{ 1.0f, 0.0f };
    };

    namespace sunbeams_projection_model
    {
        inline constexpr float minimumProjectionDenominator = 1.0e-4f;
        inline constexpr float minimumBehindOffset = 1.5f;
        inline constexpr float maximumProjectionOffset = 8.0f;
        inline constexpr float minimumDirectionMagnitude = 1.0e-5f;
        inline constexpr float maximumInputMagnitude = 1.0e8f;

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

        [[nodiscard]] inline std::array<float, 2> normalizedDirection(
            const std::array<float, 2>& candidate,
            const std::array<float, 2>& fallback) noexcept
        {
            const auto normalize = [](const std::array<float, 2>& value) {
                const auto magnitude = std::hypot(value[0], value[1]);
                if (!std::isfinite(magnitude) ||
                    magnitude < minimumDirectionMagnitude) {
                    return std::array<float, 2>{};
                }
                return std::array<float, 2>{
                    value[0] / magnitude,
                    value[1] / magnitude
                };
            };

            auto direction = normalize(candidate);
            if (direction[0] == 0.0f && direction[1] == 0.0f) {
                direction = normalize(fallback);
            }
            if (direction[0] == 0.0f && direction[1] == 0.0f) {
                direction = { 1.0f, 0.0f };
            }
            return direction;
        }

        [[nodiscard]] inline SunbeamsProjectionResult project(
            const SunbeamsProjectionInput& input) noexcept
        {
            SunbeamsProjectionResult result;
            if (!finiteValues(
                    input.worldPosition.data(),
                    input.worldPosition.size()) ||
                !finiteValues(
                    input.behindCameraFallbackDirection.data(),
                    input.behindCameraFallbackDirection.size())) {
                return result;
            }

            std::array<float, 2> accumulatedDirection{};
            for (std::size_t eyeIndex = 0;
                 eyeIndex < input.eyes.size();
                 ++eyeIndex) {
                const auto& eye = input.eyes[eyeIndex];
                if (!finiteValues(eye.origin.data(), eye.origin.size()) ||
                    !finiteValues(eye.view.data(), eye.view.size()) ||
                    !finiteValues(
                        eye.projection.data(),
                        eye.projection.size())) {
                    return {};
                }

                const std::array<float, 4> cameraRelativePosition{
                    input.worldPosition[0] - eye.origin[0],
                    input.worldPosition[1] - eye.origin[1],
                    input.worldPosition[2] - eye.origin[2],
                    1.0f
                };
                const auto viewPosition = transformRowVector(
                    cameraRelativePosition,
                    eye.view);
                const auto clipPosition = transformRowVector(
                    viewPosition,
                    eye.projection);
                if (!finiteValues(clipPosition.data(), clipPosition.size())) {
                    return {};
                }

                const bool behind =
                    clipPosition[3] <= minimumProjectionDenominator;
                result.behindCamera = result.behindCamera || behind;
                std::array<float, 2> offset{};
                std::array<float, 2> direction{};
                float maximumComponent{};
                if (behind) {
                    // Bethesda rejects non-positive depth and has no rear
                    // screen coordinate. Lock the retained radial pass to
                    // the last front-facing direction so rear head motion
                    // cannot steer the shafts through the headset.
                    direction = input.behindCameraFallbackValid ?
                        normalizedDirection(
                            input.behindCameraFallbackDirection,
                            { 1.0f, 0.0f }) :
                        normalizedDirection(
                            { clipPosition[0], clipPosition[1] },
                            input.behindCameraFallbackDirection);
                    const auto directionMaximumComponent = (std::max)(
                        std::fabs(direction[0]),
                        std::fabs(direction[1]));
                    const auto scale = minimumBehindOffset /
                        directionMaximumComponent;
                    offset = {
                        direction[0] * scale,
                        direction[1] * scale
                    };
                    maximumComponent = minimumBehindOffset;
                } else {
                    const auto denominator = (std::max)(
                        clipPosition[3],
                        minimumProjectionDenominator);
                    offset = {
                        0.5f * clipPosition[0] / denominator,
                        0.5f * clipPosition[1] / denominator
                    };
                    if (!finiteValues(offset.data(), offset.size())) {
                        return {};
                    }
                    direction = normalizedDirection(
                        offset,
                        input.behindCameraFallbackDirection);
                    maximumComponent = (std::max)(
                        std::fabs(offset[0]),
                        std::fabs(offset[1]));
                }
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
                accumulatedDirection[0] += direction[0];
                accumulatedDirection[1] += direction[1];
            }

            result.stableDirection = normalizedDirection(
                accumulatedDirection,
                input.behindCameraFallbackDirection);
            result.valid = finiteValues(
                result.publishedLocalUv.data(),
                result.publishedLocalUv.size());
            return result;
        }
    }
}
