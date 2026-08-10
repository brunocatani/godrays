#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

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

    struct DFLightShadowDiagnosticSnapshot
    {
        bool installed{};
        bool vtableOwned{};
        bool identityVerified{};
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
    };

    [[nodiscard]] bool installDFLightShadowDiagnostic() noexcept;
    [[nodiscard]] bool ownsDFLightShadowDiagnosticHook() noexcept;
    [[nodiscard]] DFLightShadowDiagnosticSnapshot
        dFLightShadowDiagnosticSnapshot() noexcept;
    void logDFLightShadowDiagnosticSnapshot(const char* trigger) noexcept;
}
