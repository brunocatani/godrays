#pragma once

#include <array>
#include <cstdint>

namespace godrays::render
{
    struct SunbeamsWorldFixSnapshot final
    {
        bool installed{};
        bool branchOwned{};
        bool cameraParamsCallOwned{};
        bool sourceValid{};
        bool projectionValid{};
        bool behindCamera{};
        std::uint64_t invocations{};
        std::uint64_t overrides{};
        std::uint64_t rejectedSources{};
        std::uint64_t rejectedProjections{};
        std::uint64_t cameraParamsInvocations{};
        std::uint64_t stereoCoordinateUploads{};
        std::uint64_t monoCoordinateFallbacks{};
        std::array<float, 3> sourceWorldPosition{};
        std::array<std::array<float, 2>, 2> eyeLocalUv{};
        std::array<float, 2> publishedLocalUv{};
    };

    [[nodiscard]] bool installSunbeamsWorldFix() noexcept;
    [[nodiscard]] bool ownsSunbeamsWorldFixHook() noexcept;
    [[nodiscard]] SunbeamsWorldFixSnapshot
        sunbeamsWorldFixSnapshot() noexcept;
}
