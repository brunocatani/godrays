#pragma once

#include <array>
#include <cstdint>

namespace godrays::render
{
    enum class GodraysDataStatus : std::uint32_t
    {
        uninitialized,
        skyUnavailable,
        tesUnavailable,
        boundaryCachesDirty,
        invalidSkyState,
        invalidGodraysForm,
        valid
    };

    struct GodraysDataSnapshot
    {
        bool initialized{};
        bool valid{};
        bool boundaryCachesFresh{};
        bool usedCellPath{};
        bool cellOverridePresent{};
        bool usedDefaultParameters{};
        GodraysDataStatus status{ GodraysDataStatus::uninitialized };
        std::uint32_t skyMode{};
        std::uint32_t skyFlags{};
        std::uint32_t firstTimeSlot{};
        std::uint32_t secondTimeSlot{};
        std::uint32_t resolvedContributions{};
        std::uint32_t defaultContributions{};
        std::uintptr_t sky{};
        std::uintptr_t tes{};
        std::uintptr_t cell{};
        std::uintptr_t currentWeather{};
        std::uintptr_t outgoingWeather{};
        std::uintptr_t cellGodrays{};
        std::array<std::uintptr_t, 4> weatherGodrays{};
        float gameHour{};
        float weatherBlend{};
        float firstTimeWeight{};
        float secondTimeWeight{};
        std::array<float, 4> timeBoundaries{};
        std::array<float, 4> contributionWeights{};
        std::array<float, 11> medium{};
        float intensity{};
    };

    [[nodiscard]] bool initializeGodraysDataDiagnostic() noexcept;
    [[nodiscard]] GodraysDataSnapshot captureGodraysDataSnapshot() noexcept;
    [[nodiscard]] const char* godraysDataStatusName(
        GodraysDataStatus status) noexcept;
}
