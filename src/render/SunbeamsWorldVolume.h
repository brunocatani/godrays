#pragma once

#include <array>
#include <cstdint>

#include <d3d11.h>
#include <wrl/client.h>

namespace godrays::render
{
    struct SunbeamsWorldVolumeSnapshot final
    {
        bool resourcesReady{};
        bool predecessorDepthReady{};
        bool receiverDiagnosticReady{};
        bool firstReportQueued{};
        bool firstReportCompleted{};
        std::int32_t lastResult{};
        std::int32_t receiverDiagnosticLastResult{};
        std::uint64_t predecessorCaptures{};
        std::uint64_t bindingAttempts{};
        std::uint64_t successfulBindings{};
        std::uint64_t fallbackDraws{};
        std::uint64_t restoreCount{};
        std::uint64_t receiverDiagnosticDispatches{};
        std::uint64_t receiverDiagnosticCompletedCaptures{};
        std::uint64_t receiverDiagnosticReadbackFailures{};
        std::uint64_t receiverDiagnosticQueueFailures{};
        std::uint64_t shadowProducerSequence{};
        std::uint64_t packetShadowBindingId{};
        std::uintptr_t depthIdentity{};
        std::uintptr_t shadowIdentity{};
        std::uintptr_t packetReferenceIdentity{};
        std::uintptr_t comparisonSampler{};
        std::uint32_t depthWidth{};
        std::uint32_t depthHeight{};
        std::uint32_t shadowArraySize{};
        std::uint32_t comparisonSamplerFilter{};
        std::uint32_t comparisonFunction{};
        bool packetReferenceMatchesPopulated{};
        std::array<float, 2> receiverBias{};
        std::array<std::array<std::array<float, 3>, 2>, 2>
            eyeOriginShadowCoordinate{};
    };

    void observeSunbeamsWorldVolumeTransition(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* nextShader) noexcept;
    void observeSunbeamsWorldVolumePixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept;

    class ScopedSunbeamsWorldVolumeBinding final
    {
    public:
        explicit ScopedSunbeamsWorldVolumeBinding(
            ID3D11DeviceContext* context) noexcept;
        ~ScopedSunbeamsWorldVolumeBinding() noexcept;

        ScopedSunbeamsWorldVolumeBinding(
            const ScopedSunbeamsWorldVolumeBinding&) = delete;
        ScopedSunbeamsWorldVolumeBinding& operator=(
            const ScopedSunbeamsWorldVolumeBinding&) = delete;

        [[nodiscard]] bool active() const noexcept
        {
            return active_;
        }

    private:
        ID3D11DeviceContext* context_{};
        std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>, 2>
            previousResources_{};
        Microsoft::WRL::ComPtr<ID3D11SamplerState> previousSampler_;
        Microsoft::WRL::ComPtr<ID3D11Buffer> previousConstants_;
        bool active_{};
    };

    [[nodiscard]] SunbeamsWorldVolumeSnapshot
        sunbeamsWorldVolumeSnapshot() noexcept;
}
