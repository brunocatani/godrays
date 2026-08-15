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
        bool rearFacing{};
        bool directionalSampling{};
        bool lineReferenceValid{};
        bool sustainedRearReportQueued{};
        bool sustainedRearReportCompleted{};
        std::uint64_t invocations{};
        std::uint64_t overrides{};
        std::uint64_t rejectedSources{};
        std::uint64_t rejectedProjections{};
        std::uint64_t sustainedRearReportQueueFailures{};
        std::uint32_t rearFrameStreak{};
        float sharedProjectiveW{};
        std::array<float, 3> sourceWorldPosition{};
        std::array<float, 3> stereoCenterOrigin{};
        std::array<float, 3> sourceWorldDirection{};
        std::array<float, 2> stableLineDirection{};
        std::array<float, 2> eyeProjectiveW{};
        std::array<bool, 2> negativeProjectiveW{};
        std::array<std::array<float, 2>, 2> frontEyeLocalUv{};
        std::array<float, 2> publishedSunParams{};
    };

    struct SunbeamsWorldSource final
    {
        bool valid{};
        std::array<float, 3> direction{};
    };

    [[nodiscard]] bool installSunbeamsWorldFix() noexcept;
    [[nodiscard]] bool ownsSunbeamsWorldFixHook() noexcept;
    [[nodiscard]] SunbeamsWorldFixSnapshot
        sunbeamsWorldFixSnapshot() noexcept;
    [[nodiscard]] bool acquireSunbeamsWorldSource(
        SunbeamsWorldSource& output) noexcept;
}
