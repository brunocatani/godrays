#pragma once

#include <array>
#include <cstdint>

namespace godrays::render
{
    inline constexpr std::size_t directionalShadowCallsiteCount = 3;
    inline constexpr std::size_t maximumDirectionalShadowCascades = 8;
    inline constexpr std::size_t maximumDirectionalShadowResources = 8;

    struct DirectionalShadowCascadeSnapshot
    {
        bool readable{};
        std::uintptr_t camera{};
        float texelScale{};
        std::int32_t rawRectX{};
        std::int32_t rawRectY{};
        std::int32_t rawRectWidth{};
        std::int32_t rawRectHeight{};
    };

    struct DirectionalShadowResourceSnapshot
    {
        bool observed{};
        bool shaderResourceBound{};
        bool shaderResourceViewCreated{};
        std::uint32_t sourceMask{};
        std::uintptr_t identity{};
        std::uint64_t observations{};
        std::uint32_t width{};
        std::uint32_t height{};
        std::uint32_t textureFormat{};
        std::uint32_t bindFlags{};
        std::uint32_t sampleCount{};
        std::uint32_t textureArraySize{};
        std::uint32_t viewFormat{};
        std::uint32_t viewDimension{};
        std::uint32_t firstArraySlice{};
        std::uint32_t viewArraySize{};
        std::uint32_t shaderResourceFormat{};
        std::int32_t shaderResourceResult{};
    };

    struct ShadowResourceDiagnosticSnapshot
    {
        bool installed{};
        std::array<bool, directionalShadowCallsiteCount> callOwned{};
        bool captureRequested{};
        bool qualified{};
        bool timedOut{};
        bool groupReadable{};
        std::uintptr_t renderTarget{};
        std::array<std::uintptr_t, directionalShadowCallsiteCount>
            callsites{};
        std::uint64_t hookInvocations{};
        std::uint64_t captureAttempts{};
        std::uint64_t successfulCaptures{};
        std::uint32_t uniqueResources{};
        std::uint32_t lastSourceIndex{};
        std::uintptr_t lastGroup{};
        std::uintptr_t lastEntries{};
        std::uint32_t lastCascadeMask{};
        std::uint32_t lastCascadeCount{};
        std::array<
            DirectionalShadowCascadeSnapshot,
            maximumDirectionalShadowCascades>
            cascades{};
        std::array<
            DirectionalShadowResourceSnapshot,
            maximumDirectionalShadowResources>
            resources{};
    };

    [[nodiscard]] bool installShadowResourceDiagnostic() noexcept;
    [[nodiscard]] bool ownsShadowResourceDiagnosticHooks() noexcept;
    [[nodiscard]] ShadowResourceDiagnosticSnapshot
        shadowResourceDiagnosticSnapshot() noexcept;
}
