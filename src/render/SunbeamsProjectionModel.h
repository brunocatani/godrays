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
    };

    struct SunbeamsProjectionResult final
    {
        bool valid{};
        std::array<bool, 2> negativeProjectiveW{};
        std::array<float, 3> stereoCenterOrigin{};
        std::array<float, 3> sourceWorldDirection{};
        std::array<float, 2> eyeProjectiveW{};
        std::array<std::array<float, 2>, 2> eyeLocalUv{};
        std::array<float, 2> publishedLocalUv{};
    };

    namespace sunbeams_projection_model
    {
        inline constexpr float minimumProjectionDenominator = 1.0e-4f;
        inline constexpr float maximumProjectionOffset = 8.0f;
        inline constexpr float minimumWorldDirectionMagnitude = 1.0e-5f;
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
                    input.worldPosition.size())) {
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
            for (std::size_t eyeIndex = 0;
                 eyeIndex < input.eyes.size();
                 ++eyeIndex) {
                const auto& eye = input.eyes[eyeIndex];
                const auto viewDirection = transformRowVector(
                    worldDirection,
                    eye.view);
                const auto clipPosition = transformRowVector(
                    viewDirection,
                    eye.projection);
                if (!finiteValues(clipPosition.data(), clipPosition.size())) {
                    return {};
                }

                result.eyeProjectiveW[eyeIndex] = clipPosition[3];
                result.negativeProjectiveW[eyeIndex] =
                    std::signbit(clipPosition[3]);
                const auto denominator = std::copysign(
                    (std::max)(
                        std::fabs(clipPosition[3]),
                        minimumProjectionDenominator),
                    clipPosition[3]);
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
            }

            result.valid = finiteValues(
                result.publishedLocalUv.data(),
                result.publishedLocalUv.size());
            return result;
        }
    }
}
