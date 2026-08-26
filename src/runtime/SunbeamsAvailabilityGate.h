#pragma once

#include <cstdint>

namespace godrays::runtime
{
    using GodraysPolicyConsumer = void (*)(bool enabled) noexcept;

    struct SunbeamsAvailabilitySnapshot final
    {
        bool started{};
        bool contractValid{};
        bool configResolved{};
        bool godraysRequested{};
        bool settingValue{};
        bool availabilityValue{};
        std::uint64_t applications{};
        std::uint64_t acceptedReloads{};
        std::uint64_t rejectedReloads{};
        std::uint64_t hotReloadEvents{};
        bool hotReloadStarted{};
        bool hotReloadRunning{};
    };

    [[nodiscard]] bool startSunbeamsAvailabilityGate() noexcept;
    [[nodiscard]] bool startSunbeamsAvailabilityHotReload(
        GodraysPolicyConsumer consumer) noexcept;
    void restoreSunbeamsAvailabilityGate() noexcept;
    void refreshSunbeamsAvailabilityGate() noexcept;
    [[nodiscard]] SunbeamsAvailabilitySnapshot
        sunbeamsAvailabilitySnapshot() noexcept;
}
