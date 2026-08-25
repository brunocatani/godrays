#pragma once

#include <cstdint>

#include <d3d11.h>

namespace godrays::render
{
    struct SunbeamsOwnedRendererSnapshot final
    {
        bool enabled{};
        bool preparationAttempted{};
        bool shadersReady{};
        bool resourcesReady{};
        bool temporalHistoryValid{};
        bool firstDrawReported{};
        std::int32_t lastResult{};
        std::uint64_t attempts{};
        std::uint64_t draws{};
        std::uint64_t failures{};
        std::uint64_t temporalFrames{};
        std::uint64_t temporalResets{};
        std::uint32_t fullWidth{};
        std::uint32_t fullHeight{};
        std::uint32_t halfWidth{};
        std::uint32_t halfHeight{};
        std::uint32_t froxelWidth{};
        std::uint32_t froxelHeight{};
        std::uint32_t froxelDepth{};
        std::uint32_t froxelFormat{};
        std::uint64_t froxelDispatches{};
    };

    [[nodiscard]] bool prepareSunbeamsOwnedRenderer() noexcept;
    void setSunbeamsOwnedRendererEnabled(bool enabled) noexcept;
    void renderSunbeamsOwnedRenderer(
        ID3D11DeviceContext* context) noexcept;
    [[nodiscard]] SunbeamsOwnedRendererSnapshot
        sunbeamsOwnedRendererSnapshot() noexcept;
}
