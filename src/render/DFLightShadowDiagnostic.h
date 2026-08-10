#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <wrl/client.h>

struct ID3D11ShaderResourceView;

namespace godrays::render
{
    inline constexpr std::size_t dFLightEyeCount = 2;
    inline constexpr std::size_t dFLightCascadeCount = 4;
    inline constexpr std::size_t dFLightMatrixRowCount = 3;
    inline constexpr std::size_t dFLightMatrixColumnCount = 4;

    using DFLightMatrixRow =
        std::array<float, dFLightMatrixColumnCount>;
    using DFLightCascadeMatrix =
        std::array<DFLightMatrixRow, dFLightMatrixRowCount>;
    using DFLightEyeMatrices =
        std::array<DFLightCascadeMatrix, dFLightCascadeCount>;

    struct DFLightShadowProjectionSnapshot
    {
        bool stable{};
        std::uint64_t captureId{};
        std::uint32_t descriptor{};
        std::uint32_t matrixFiniteMask{};
        std::uint32_t matrixNonZeroMask{};
        std::array<DFLightEyeMatrices, dFLightEyeCount> matrices{};
    };

    struct DFLightShadowDiagnosticSnapshot
    {
        bool installed{};
        bool vtableOwned{};
        bool techniqueVtableOwned{};
        bool bindingCallOwned{};
        bool identityVerified{};
        bool bindingIdentityVerified{};
        bool protectionRestored{};
        bool captureStable{};
        std::uint64_t invocations{};
        std::uint64_t directionalInvocations{};
        std::uint64_t successfulCaptures{};
        std::uint64_t rejectedCaptures{};
        std::uint64_t contendedCaptures{};
        bool firstCaptureReportQueued{};
        bool firstCaptureReportCompleted{};
        std::uint64_t firstCaptureReportQueueFailures{};
        std::uint32_t lastDescriptor{};
        std::uint8_t splitBlendLocation{ 0xFF };
        std::uint8_t splitDistanceLocation{ 0xFF };
        std::uint8_t matrixLocation{ 0xFF };
        std::uint8_t projectionLocation{ 0xFF };
        std::uintptr_t metadata{};
        std::uintptr_t constantGroup{};
        std::uintptr_t staging{};
        bool splitBlendValid{};
        bool splitDistancesValid{};
        bool projectionValid{};
        std::array<float, 4> splitBlend{};
        std::array<float, 4> splitDistances{};
        std::array<float, 4> projection{};
        std::array<DFLightEyeMatrices, dFLightEyeCount> matrices{};
        std::array<bool, dFLightEyeCount * dFLightCascadeCount>
            matrixFinite{};
        std::array<bool, dFLightEyeCount * dFLightCascadeCount>
            matrixNonZero{};
        bool bindingCaptureStable{};
        std::uint64_t bindingCallInvocations{};
        std::uint64_t bindingCaptureAttempts{};
        std::uint64_t successfulBindingCaptures{};
        std::uint64_t rejectedBindingCaptures{};
        bool firstBindingReportQueued{};
        bool firstBindingReportCompleted{};
        std::uint64_t firstBindingReportQueueFailures{};
        std::uint32_t bindingFailureStage{};
        std::uintptr_t packetBuilder{};
        std::uint32_t bindingSlot{};
        std::int32_t resourceId{ -1 };
        std::int32_t auxiliary0{};
        std::int32_t auxiliary1{};
        std::int32_t auxiliary2{};
        std::int32_t remappedResourceIndex{ -1 };
        std::uintptr_t resolvedResourceEntry{};
        std::uintptr_t packetResourceEntry{};
        bool packetEntryMatches{};
        std::uintptr_t resolvedShaderResourceView{};
        std::uintptr_t textureIdentity{};
        std::uint32_t textureWidth{};
        std::uint32_t textureHeight{};
        std::uint32_t textureArraySize{};
        std::uint32_t textureFormat{};
        std::uint32_t textureBindFlags{};
        std::uint32_t textureSampleCount{};
        std::uint32_t viewFormat{};
        std::uint32_t viewDimension{};
        std::uint32_t firstArraySlice{};
        std::uint32_t viewArraySize{};
        bool textureContractValid{};
        bool resourceCensusMatched{};
        std::uint32_t resourceCensusIndex{ static_cast<std::uint32_t>(-1) };
    };

    [[nodiscard]] bool installDFLightShadowDiagnostic() noexcept;
    [[nodiscard]] bool ownsDFLightShadowDiagnosticHook() noexcept;
    [[nodiscard]] DFLightShadowDiagnosticSnapshot
        dFLightShadowDiagnosticSnapshot() noexcept;
    [[nodiscard]] bool acquireQualifiedDFLightShadowResource(
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output) noexcept;
    [[nodiscard]] bool acquireDFLightShadowProjection(
        DFLightShadowProjectionSnapshot& output) noexcept;
    void logDFLightShadowDiagnosticSnapshot(const char* trigger) noexcept;
}
