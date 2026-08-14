#pragma once

#include <array>
#include <cstdint>

#include "render/SunbeamsProjectionModel.h"

namespace godrays::render
{
    struct StereoCameraSnapshot
    {
        bool valid{};
        std::array<std::array<float, 16>, 2> recordMatrix50{};
        std::array<std::array<float, 16>, 2> recordMatrix90{};
        std::array<std::array<float, 16>, 2> recordMatrixD0{};
        std::array<float, 16> inversePrimary{};
        std::array<std::array<float, 16>, 2> inverseComposite{};
        std::array<std::array<float, 4>, 2> origin{};
        std::array<float, 2> matrix50Times90Error{};
        std::array<float, 2> matrix90Times50Error{};
        float matrix50EyeDifference{};
        float matrix90EyeDifference{};
        float matrixD0EyeDifference{};
        float primaryDeterminant{};
        std::array<float, 2> determinant{};
    };

    [[nodiscard]] bool initializeStereoCameraReader() noexcept;
    [[nodiscard]] StereoCameraSnapshot captureStereoCameraSnapshot() noexcept;
    [[nodiscard]] bool captureSunbeamsProjectionEyes(
        std::array<SunbeamsProjectionEye, 2>& output) noexcept;
}
