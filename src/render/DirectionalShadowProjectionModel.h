#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace godrays::render::directional_shadow_projection_model
{
    inline constexpr std::size_t cascadeCount = 2;
    inline constexpr std::size_t projectionRowCount = 3;

    struct CascadeInput final
    {
        bool active{};
        float splitDistance{};
        std::array<float, 16> nativeTextureProjection{};
        std::array<std::array<float, 3>, 3> builderBasis{};
        std::array<float, 3> builderPosition{};
    };

    struct ProjectionResult final
    {
        bool valid{};
        std::array<
            std::array<std::array<float, 4>, projectionRowCount>,
            cascadeCount>
            absoluteWorldRows{};
        std::array<float, cascadeCount> splitDistances{};
    };

    template <std::size_t Size>
    [[nodiscard]] inline bool finiteValues(
        const std::array<float, Size>& values) noexcept
    {
        for (const auto value : values) {
            if (!std::isfinite(value)) {
                return false;
            }
        }
        return true;
    }

    [[nodiscard]] inline ProjectionResult buildAbsoluteWorldRows(
        const std::array<CascadeInput, cascadeCount>& input) noexcept
    {
        ProjectionResult result;
        for (std::size_t cascade = 0; cascade < input.size(); ++cascade) {
            const auto& source = input[cascade];
            if (!source.active || !std::isfinite(source.splitDistance) ||
                source.splitDistance <= 0.0F ||
                !finiteValues(source.nativeTextureProjection) ||
                !finiteValues(source.builderPosition)) {
                return {};
            }
            if (cascade != 0 &&
                source.splitDistance <= input[cascade - 1].splitDistance) {
                return {};
            }

            result.splitDistances[cascade] = source.splitDistance;
            for (std::size_t row = 0; row < projectionRowCount; ++row) {
                if (!finiteValues(source.builderBasis[row])) {
                    return {};
                }

                const auto projectionScale =
                    source.nativeTextureProjection[row * 5];
                auto& output = result.absoluteWorldRows[cascade][row];
                float translatedPosition{};
                for (std::size_t column = 0; column < 3; ++column) {
                    output[column] = projectionScale *
                        source.builderBasis[row][column];
                    translatedPosition += output[column] *
                        source.builderPosition[column];
                }
                output[3] = source.nativeTextureProjection[12 + row] -
                    translatedPosition;
                if (!finiteValues(output)) {
                    return {};
                }
            }
        }

        result.valid = true;
        return result;
    }
}
