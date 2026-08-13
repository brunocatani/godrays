#pragma once

#include <cstdint>

struct ID3D11Texture2D;

namespace godrays::render
{
    struct StereoDiagnosticSnapshot
    {
        bool enabled{};
        bool initialized{};
        bool initializationFailed{};
        std::uint64_t renderAttempts{};
        std::uint64_t suppressedDraws{};
        std::uint64_t successfulDraws{};
        std::uint64_t failedDraws{};
        std::uint64_t shadowSampleDraws{};
        bool shadowResourceReady{};
        std::uint32_t targetWidth{};
        std::uint32_t targetHeight{};
        std::uint32_t targetFormat{};
        std::int32_t lastResult{};
    };

    void setStereoDiagnosticOverlayEnabled(bool enabled) noexcept;
    void renderStereoDiagnostic(ID3D11Texture2D* texture) noexcept;
    [[nodiscard]] StereoDiagnosticSnapshot stereoDiagnosticSnapshot() noexcept;
}
