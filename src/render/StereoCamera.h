#pragma once

#include <array>
#include <cstdint>

namespace godrays::render
{
    struct StereoCameraSnapshot
    {
        bool valid{};
        std::array<float, 16> inversePrimary{};
        std::array<std::array<float, 16>, 2> inverseComposite{};
        std::array<std::array<float, 4>, 2> origin{};
        float primaryDeterminant{};
        std::array<float, 2> determinant{};
    };

    [[nodiscard]] bool initializeStereoCameraReader() noexcept;
    [[nodiscard]] StereoCameraSnapshot captureStereoCameraSnapshot() noexcept;
}
