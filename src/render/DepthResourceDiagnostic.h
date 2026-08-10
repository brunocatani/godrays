#pragma once

#include <cstdint>

struct ID3D11Texture2D;

namespace godrays::render
{
    struct DepthResourceDiagnosticSnapshot
    {
        bool installed{};
        bool callOwned{};
        bool captureRequested{};
        bool qualified{};
        bool timedOut{};
        bool shaderResourceBound{};
        bool shaderResourceViewCreated{};
        std::uintptr_t commitTarget{};
        std::uintptr_t captureCallsite{};
        std::uint64_t hookInvocations{};
        std::uint64_t captureAttempts{};
        std::uint64_t matchingCaptures{};
        std::uint32_t colorWidth{};
        std::uint32_t colorHeight{};
        std::uint32_t colorFormat{};
        std::uint32_t colorBindFlags{};
        std::uint32_t depthWidth{};
        std::uint32_t depthHeight{};
        std::uint32_t depthFormat{};
        std::uint32_t depthBindFlags{};
        std::uint32_t depthSampleCount{};
        std::uint32_t depthViewFormat{};
        std::uint32_t depthViewDimension{};
        std::uint32_t depthViewFlags{};
        std::uint32_t depthComparison{};
        std::uint32_t shaderResourceFormat{};
        std::int32_t shaderResourceResult{};
    };

    [[nodiscard]] bool installDepthResourceDiagnostic() noexcept;
    [[nodiscard]] bool ownsDepthResourceDiagnosticHook() noexcept;
    void noteSubmittedDepthTarget(ID3D11Texture2D* texture) noexcept;
    [[nodiscard]] DepthResourceDiagnosticSnapshot
        depthResourceDiagnosticSnapshot() noexcept;
}
