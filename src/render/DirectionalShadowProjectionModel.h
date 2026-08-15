#pragma once

#include <array>
#include <cmath>
#include <cstddef>

namespace godrays::render::directional_shadow_projection_model
{
    inline constexpr std::size_t cascadeCount = 2;
    inline constexpr std::size_t projectionRowCount = 3;
    inline constexpr std::array<float, cascadeCount>
        nativeReceiverBiasScale{ 0.275F, 1.0F };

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
        std::array<float, cascadeCount> receiverBias{};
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
            // The native DFLight shader subtracts 0.275 / depthSpan for
            // cascade 0 and 1.0 / depthSpan for cascade 1. The populated
            // texture projection stores -1 / depthSpan in M[2][2], so keep
            // the comparison bias in the same normalized depth domain.
            result.receiverBias[cascade] =
                nativeReceiverBiasScale[cascade] *
                std::abs(source.nativeTextureProjection[10]);
            if (!std::isfinite(result.receiverBias[cascade]) ||
                result.receiverBias[cascade] <= 0.0F) {
                return {};
            }
            for (std::size_t row = 0; row < projectionRowCount; ++row) {
                // Fallout4VR.exe 1.2.72.0 0x14286F350 consumes the camera
                // basis in projection-axis order +0x90, +0x80, +0x70. The
                // capture stores those fields in address order, so projection
                // row 0 must use captured basis 2, row 1 basis 1, and row 2
                // basis 0. Forward address order incorrectly turns the
                // light-camera depth displacement into shadow U.
                const auto projectionBasisIndex =
                    projectionRowCount - row - 1;
                if (!finiteValues(
                        source.builderBasis[projectionBasisIndex])) {
                    return {};
                }

                const auto projectionScale =
                    source.nativeTextureProjection[row * 5];
                auto& output = result.absoluteWorldRows[cascade][row];
                float translatedPosition{};
                for (std::size_t column = 0; column < 3; ++column) {
                    output[column] = projectionScale *
                        source.builderBasis[projectionBasisIndex][column];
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
