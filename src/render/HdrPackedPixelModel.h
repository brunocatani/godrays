#pragma once

#include <array>
#include <cmath>
#include <cstdint>
#include <limits>

namespace godrays::render
{
    struct HdrRgb
    {
        float red{};
        float green{};
        float blue{};
    };

    [[nodiscard]] inline float decodeUnsignedFloat(
        std::uint32_t value,
        std::uint32_t mantissaBits) noexcept
    {
        const auto mantissaMask = (1u << mantissaBits) - 1u;
        const auto mantissa = value & mantissaMask;
        const auto exponent = (value >> mantissaBits) & 0x1Fu;
        if (exponent == 0) {
            return std::ldexp(
                static_cast<float>(mantissa),
                1 - 15 - static_cast<int>(mantissaBits));
        }
        if (exponent == 0x1Fu) {
            return mantissa == 0 ?
                std::numeric_limits<float>::infinity() :
                std::numeric_limits<float>::quiet_NaN();
        }
        return std::ldexp(
            1.0F +
                static_cast<float>(mantissa) /
                    static_cast<float>(1u << mantissaBits),
            static_cast<int>(exponent) - 15);
    }

    [[nodiscard]] inline HdrRgb decodeR11G11B10Float(
        std::uint32_t packed) noexcept
    {
        return {
            decodeUnsignedFloat(packed & 0x7FFu, 6),
            decodeUnsignedFloat((packed >> 11) & 0x7FFu, 6),
            decodeUnsignedFloat((packed >> 22) & 0x3FFu, 5),
        };
    }

    [[nodiscard]] inline std::array<float, 3> absoluteHdrDifference(
        std::uint32_t left,
        std::uint32_t right) noexcept
    {
        const auto first = decodeR11G11B10Float(left);
        const auto second = decodeR11G11B10Float(right);
        return {
            std::abs(first.red - second.red),
            std::abs(first.green - second.green),
            std::abs(first.blue - second.blue),
        };
    }
}
