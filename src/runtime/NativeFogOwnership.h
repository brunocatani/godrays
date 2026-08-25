#pragma once

#include <cstdint>

namespace godrays::runtime
{
    struct NativeFogOwnershipSnapshot final
    {
        bool started{};
        bool customAtmosphereEnabled{};
        bool originalFogEnabled{};
        bool currentFogEnabled{};
        std::uint64_t applications{};
    };

    [[nodiscard]] bool startNativeFogOwnership(
        bool customAtmosphereEnabled) noexcept;
    void setCustomAtmosphereEnabled(bool enabled) noexcept;
    void restoreNativeFogOwnership() noexcept;
    [[nodiscard]] NativeFogOwnershipSnapshot
        nativeFogOwnershipSnapshot() noexcept;
}
