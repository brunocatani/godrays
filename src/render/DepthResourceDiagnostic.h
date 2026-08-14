#pragma once

#include <cstdint>

#include <d3d11.h>
#include <wrl/client.h>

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

    struct SceneDepthFrame
    {
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> view;
        std::uint64_t frameEpoch{};
        std::uint32_t comparison{};
        std::uint32_t width{};
        std::uint32_t height{};

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return view && frameEpoch != 0 && width != 0 && height != 0;
        }
    };

    struct CurrentSceneDepthObservation
    {
        bool available{};
        std::uintptr_t view{};
        std::uint64_t currentEpoch{};
        std::uint64_t capturedEpoch{};
        std::uint32_t comparison{};
        std::uint32_t width{};
        std::uint32_t height{};
    };

    [[nodiscard]] bool installDepthResourceDiagnostic() noexcept;
    [[nodiscard]] bool ownsDepthResourceDiagnosticHook() noexcept;
    void noteSubmittedDepthTarget(ID3D11Texture2D* texture) noexcept;
    [[nodiscard]] SceneDepthFrame acquireDepthForSubmittedTarget(
        ID3D11Texture2D* texture,
        const D3D11_TEXTURE2D_DESC& description) noexcept;
    [[nodiscard]] CurrentSceneDepthObservation
        inspectCurrentSceneDepth() noexcept;
    [[nodiscard]] std::uint64_t currentDepthResourceFrameEpoch() noexcept;
    void advanceDepthResourceFrame() noexcept;
    [[nodiscard]] DepthResourceDiagnosticSnapshot
        depthResourceDiagnosticSnapshot() noexcept;
}
