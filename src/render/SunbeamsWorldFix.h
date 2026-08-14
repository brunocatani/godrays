#pragma once

#include <array>
#include <cstdint>

namespace godrays::render
{
    struct SunbeamsWorldFixSnapshot final
    {
        bool installed{};
        bool branchOwned{};
        bool sourceValid{};
        bool projectionValid{};
        std::uint64_t invocations{};
        std::uint64_t overrides{};
        std::uint64_t rejectedSources{};
        std::uint64_t rejectedProjections{};
        std::array<float, 3> sourceWorldPosition{};
        std::array<float, 3> stereoCenterOrigin{};
        std::array<float, 3> sourceWorldDirection{};
        std::array<float, 2> eyeProjectiveW{};
        std::array<bool, 2> negativeProjectiveW{};
        std::array<std::array<float, 2>, 2> eyeLocalUv{};
        std::array<float, 2> publishedLocalUv{};
    };

    [[nodiscard]] bool installSunbeamsWorldFix() noexcept;
    [[nodiscard]] bool ownsSunbeamsWorldFixHook() noexcept;
    [[nodiscard]] SunbeamsWorldFixSnapshot
        sunbeamsWorldFixSnapshot() noexcept;
}
