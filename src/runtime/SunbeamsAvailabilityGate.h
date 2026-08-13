#pragma once

#include <cstdint>

namespace godrays::runtime
{
    struct SunbeamsAvailabilitySnapshot final
    {
        bool started{};
        bool contractValid{};
        bool configResolved{};
        bool requested{};
        bool stereoDiagnosticOverlayRequested{};
        bool settingValue{};
        bool availabilityValue{};
        std::uint64_t applications{};
        std::uint64_t acceptedReloads{};
        std::uint64_t rejectedReloads{};
    };

    [[nodiscard]] bool startSunbeamsAvailabilityGate() noexcept;
    void restoreSunbeamsAvailabilityGate() noexcept;
    void refreshSunbeamsAvailabilityGate() noexcept;
    [[nodiscard]] SunbeamsAvailabilitySnapshot
        sunbeamsAvailabilitySnapshot() noexcept;
}
