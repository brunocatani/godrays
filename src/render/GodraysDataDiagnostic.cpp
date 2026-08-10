#include "PCH.h"

#include "render/GodraysDataDiagnostic.h"

#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <array>
#include <cmath>
#include <cstddef>

namespace godrays::render
{
    namespace
    {
        constexpr std::uintptr_t skySingletonCellRva = 0x5A3D000;
        constexpr std::uintptr_t tesSingletonCellRva = 0x5B042C0;
        constexpr std::uintptr_t beginSunriseCacheRva = 0x5A3D090;
        constexpr std::uintptr_t sunriseEndCacheRva = 0x5A3CF8C;
        constexpr std::uintptr_t sunsetBeginCacheRva = 0x5A3CF90;
        constexpr std::uintptr_t endSunsetCacheRva = 0x5A3D094;
        constexpr std::uintptr_t godraysVtableRva = 0x2CB7CF8;

        constexpr std::uintptr_t skySingletonIdentityRva = 0x12FB50;
        constexpr std::uintptr_t skyConstructorIdentityRva = 0x6395A5;
        constexpr std::uintptr_t skyTimeIdentityRva = 0x63E628;
        constexpr std::uintptr_t skyCurrentWeatherIdentityRva = 0x63E64C;
        constexpr std::uintptr_t skyBlendIdentityRva = 0x63E6B6;
        constexpr std::uintptr_t skyOutgoingWeatherIdentityRva = 0x63E7E0;
        constexpr std::uintptr_t getCurrentCellRva = 0xF5360;
        constexpr std::uintptr_t tesSingletonUseIdentityRva = 0x639BA5;
        constexpr std::uintptr_t cellGodraysResolverRva = 0x39BA60;
        constexpr std::uintptr_t weatherResolveSlotsIdentityRva = 0x47647F;
        constexpr std::uintptr_t weatherResolveGodraysIdentityRva = 0x4764EE;
        constexpr std::uintptr_t godraysConstructorIdentityRva = 0x35A07E;
        constexpr std::uintptr_t beginSunriseIdentityRva = 0x6446FA;
        constexpr std::uintptr_t sunriseEndIdentityRva = 0x633FED;
        constexpr std::uintptr_t sunsetBeginIdentityRva = 0x63403D;
        constexpr std::uintptr_t endSunsetIdentityRva = 0x64487B;

        constexpr std::uintptr_t skyCurrentWeatherOffset = 0x48;
        constexpr std::uintptr_t skyOutgoingWeatherOffset = 0x50;
        constexpr std::uintptr_t skyGameHourOffset = 0x348;
        constexpr std::uintptr_t skyWeatherBlendOffset = 0x350;
        constexpr std::uintptr_t skyModeOffset = 0x35C;
        constexpr std::uintptr_t skyFlagsOffset = 0x384;
        constexpr std::uintptr_t weatherGodraysSlotsOffset = 0xE38;
        constexpr std::size_t weatherGodraysSlotCount = 8;
        constexpr std::uint32_t boundaryCacheDirtyMask = 0x6C00;
        constexpr std::uint32_t cellBypassSkyMode = 3;
        constexpr std::uint8_t godraysFormType = 0x9D;
        constexpr std::size_t godraysDataFloatCount = 15;
        constexpr float maximumMagnitude = 1.0e8f;
        constexpr float quarter = 0.25f;
        constexpr std::array<float, 11> defaultMedium{
            0.6f, 1.52f, 3.31f,
            2.0f, 2.0f, 2.0f,
            1.0f, 1.0f, 1.0f,
            0.75f, 0.0f
        };
        constexpr std::array<float, 3> scatteringConversion{
            0.18f, 0.46f, 1.0f
        };

        // Fallout4VR.exe 1.2.72.0 raw identities. These independently bind
        // every read/call below to the verified VR executable layout.
        constexpr std::array<std::uint8_t, 20> skySingletonIdentity{
            0x48, 0x83, 0xEC, 0x28,
            0x48, 0x8B, 0x05, 0xA5, 0xD4, 0x90, 0x05,
            0x48, 0x85, 0xC0,
            0x0F, 0x85, 0x80, 0x00, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 21> skyConstructorIdentity{
            0x48, 0xC7, 0x87, 0x48, 0x03, 0x00, 0x00,
            0x00, 0x00, 0x20, 0x41,
            0xC7, 0x87, 0x5C, 0x03, 0x00, 0x00,
            0x04, 0x00, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 18> skyTimeIdentity{
            0xF3, 0x0F, 0x10, 0x86, 0x48, 0x03, 0x00, 0x00,
            0x48, 0x89, 0x44, 0x24, 0x20,
            0xE8, 0xF6, 0x41, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 12> skyCurrentWeatherIdentity{
            0x48, 0x8B, 0x4E, 0x48,
            0x44, 0x8B, 0xAC, 0x24, 0xF8, 0x00, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 22> skyBlendIdentity{
            0x0F, 0x28, 0xD7,
            0x48, 0x8D, 0x53, 0x20,
            0x48, 0x8D, 0x0D, 0x7C, 0xC6, 0x3F, 0x05,
            0xF3, 0x0F, 0x59, 0x96, 0x50, 0x03, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 21> skyOutgoingWeatherIdentity{
            0x48, 0x8B, 0x4E, 0x50,
            0x48, 0x85, 0xC9,
            0x0F, 0x84, 0x78, 0x01, 0x00, 0x00,
            0x44, 0x0F, 0x2F, 0x8E, 0x50, 0x03, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 41> getCurrentCellIdentity{
            0x48, 0x8B, 0x41, 0x58,
            0x48, 0x85, 0xC0,
            0x75, 0x1E,
            0x8B, 0x51, 0x48,
            0x81, 0xFA, 0xFF, 0xFF, 0xFF, 0x7F,
            0x74, 0x11,
            0x44, 0x8B, 0x41, 0x4C,
            0x41, 0x81, 0xF8, 0xFF, 0xFF, 0xFF, 0x7F,
            0x0F, 0x85, 0x8B, 0x36, 0x00, 0x00,
            0x33, 0xC0, 0xF3, 0xC3
        };
        constexpr std::array<std::uint8_t, 17> tesSingletonUseIdentity{
            0x48, 0x8B, 0x0D, 0x14, 0xA7, 0x4C, 0x05,
            0xE8, 0xAF, 0xB7, 0xAB, 0xFF,
            0x48, 0x85, 0xC0, 0x74, 0x14
        };
        constexpr std::array<std::uint8_t, 48> cellGodraysResolverIdentity{
            0x40, 0x53, 0x48, 0x83, 0xEC, 0x20,
            0x48, 0x8B, 0xD9,
            0x48, 0x8B, 0x49, 0x48,
            0xE8, 0xDE, 0xA9, 0xCF, 0xFF,
            0x48, 0x85, 0xC0, 0x75, 0x13,
            0x48, 0x8B, 0x8B, 0xD8, 0x00, 0x00, 0x00,
            0x48, 0x85, 0xC9, 0x74, 0x07,
            0x48, 0x8B, 0x81, 0xB0, 0x00, 0x00, 0x00,
            0x48, 0x83, 0xC4, 0x20, 0x5B, 0xC3
        };
        constexpr std::array<std::uint8_t, 15> weatherResolveSlotsIdentity{
            0x48, 0x8D, 0x99, 0x38, 0x0E, 0x00, 0x00,
            0xBE, 0x08, 0x00, 0x00, 0x00,
            0x45, 0x33, 0xFF
        };
        constexpr std::array<std::uint8_t, 93> weatherResolveGodraysIdentity{
            0x8B, 0x03, 0x89, 0x45, 0x20, 0x85, 0xC0, 0x74, 0x50,
            0x83, 0xCA, 0xFF, 0x48, 0x8B, 0xCF,
            0xE8, 0xBE, 0x3D, 0xCE, 0xFF,
            0x48, 0x8D, 0x4D, 0x20, 0x48, 0x8B, 0xD0,
            0xE8, 0x12, 0x51, 0xCE, 0xFF,
            0x8B, 0x4D, 0x20,
            0xE8, 0xAA, 0x33, 0xCE, 0xFF,
            0x4C, 0x8D, 0x0D, 0x2B, 0x12, 0x28, 0x03,
            0x4C, 0x8D, 0x05, 0x1C, 0xAC, 0x27, 0x03,
            0x33, 0xD2, 0x48, 0x8B, 0xC8,
            0x44, 0x89, 0x7C, 0x24, 0x20,
            0xE8, 0xCF, 0xB0, 0x51, 0x02,
            0x48, 0x89, 0x03, 0x48, 0x85, 0xC0, 0x75, 0x0C,
            0x48, 0x8B, 0x07, 0x48, 0x8B, 0xCF,
            0xFF, 0x90, 0xC8, 0x01, 0x00, 0x00,
            0x48, 0x83, 0xC3, 0x08
        };
        constexpr std::array<std::uint8_t, 109> godraysConstructorIdentity{
            0x48, 0x8D, 0x05, 0x73, 0xDC, 0x95, 0x02,
            0x48, 0x89, 0x03,
            0xC7, 0x43, 0x20, 0xEC, 0x51, 0x38, 0x3E,
            0xC7, 0x43, 0x24, 0x1F, 0x85, 0xEB, 0x3E,
            0xC7, 0x43, 0x28, 0x00, 0x00, 0x80, 0x3F,
            0xC7, 0x43, 0x2C, 0x00, 0x00, 0x80, 0x3F,
            0xC7, 0x43, 0x30, 0x00, 0x00, 0x80, 0x3F,
            0xC7, 0x43, 0x34, 0x00, 0x00, 0x80, 0x3F,
            0xC7, 0x43, 0x38, 0x00, 0x00, 0x80, 0x3F,
            0xC7, 0x43, 0x3C, 0x00, 0x00, 0x00, 0x3F,
            0xC7, 0x43, 0x40, 0x00, 0x00, 0x80, 0x3E,
            0xC7, 0x43, 0x44, 0x00, 0x00, 0x80, 0x3F,
            0xC7, 0x43, 0x48, 0x00, 0x00, 0x40, 0x40,
            0xC7, 0x43, 0x4C, 0x00, 0x00, 0x00, 0x40,
            0x48, 0xC7, 0x43, 0x50, 0x00, 0x00, 0x80, 0x40,
            0xC7, 0x43, 0x58, 0x00, 0x00, 0x40, 0x3F
        };
        constexpr std::array<std::uint8_t, 9> beginSunriseIdentity{
            0xF3, 0x0F, 0x10, 0x05, 0x8E, 0x89, 0x3F, 0x05, 0xC3
        };
        constexpr std::array<std::uint8_t, 9> sunriseEndIdentity{
            0xF3, 0x0F, 0x10, 0x05, 0x97, 0x8F, 0x40, 0x05, 0xC3
        };
        constexpr std::array<std::uint8_t, 9> sunsetBeginIdentity{
            0xF3, 0x0F, 0x10, 0x05, 0x4B, 0x8F, 0x40, 0x05, 0xC3
        };
        constexpr std::array<std::uint8_t, 9> endSunsetIdentity{
            0xF3, 0x0F, 0x10, 0x05, 0x11, 0x88, 0x3F, 0x05, 0xC3
        };

        struct SkyFields
        {
            std::uintptr_t climate{};
            std::uintptr_t currentWeather{};
            std::uintptr_t outgoingWeather{};
            std::array<std::byte, 0x2F0> beforeGameHour{};
            float gameHour{};
            std::array<std::byte, 4> beforeWeatherBlend{};
            float weatherBlend{};
            std::array<std::byte, 8> beforeMode{};
            std::uint32_t mode{};
            std::array<std::byte, 0x24> beforeFlags{};
            std::uint32_t flags{};
        };

        struct GodraysFormFields
        {
            std::uintptr_t vtable{};
            std::array<std::byte, 0x12> beforeFormType{};
            std::uint8_t formType{};
            std::array<std::byte, 5> beforeData{};
            std::array<float, 3> colorAir{};
            std::array<float, 3> extinction{};
            std::array<float, 3> emission{};
            float intensity{};
            float scatteringScale{};
            float extinctionMultiplier{};
            float emissionMultiplier{};
            float phaseBack{};
            float phaseForward{};
        };

        static_assert(offsetof(SkyFields, currentWeather) ==
            skyCurrentWeatherOffset - 0x40);
        static_assert(offsetof(SkyFields, outgoingWeather) ==
            skyOutgoingWeatherOffset - 0x40);
        static_assert(offsetof(SkyFields, gameHour) ==
            skyGameHourOffset - 0x40);
        static_assert(offsetof(SkyFields, weatherBlend) ==
            skyWeatherBlendOffset - 0x40);
        static_assert(offsetof(SkyFields, mode) == skyModeOffset - 0x40);
        static_assert(offsetof(SkyFields, flags) == skyFlagsOffset - 0x40);
        static_assert(sizeof(SkyFields) == skyFlagsOffset - 0x40 + 4);
        static_assert(offsetof(GodraysFormFields, formType) == 0x1A);
        static_assert(offsetof(GodraysFormFields, colorAir) == 0x20);
        static_assert(offsetof(GodraysFormFields, extinction) == 0x2C);
        static_assert(offsetof(GodraysFormFields, emission) == 0x38);
        static_assert(offsetof(GodraysFormFields, intensity) == 0x44);
        static_assert(offsetof(GodraysFormFields, scatteringScale) == 0x48);
        static_assert(offsetof(GodraysFormFields, extinctionMultiplier) == 0x4C);
        static_assert(offsetof(GodraysFormFields, emissionMultiplier) == 0x50);
        static_assert(offsetof(GodraysFormFields, phaseBack) == 0x54);
        static_assert(offsetof(GodraysFormFields, phaseForward) == 0x58);
        static_assert(sizeof(GodraysFormFields) == 0x60);

        using GetCurrentCell = std::uintptr_t (*)(std::uintptr_t tes);
        using ResolveCellGodrays = std::uintptr_t (*)(std::uintptr_t cell);

        struct TimeBlend
        {
            std::uint32_t firstSlot{ 3 };
            std::uint32_t secondSlot{ 3 };
            float firstWeight{ 1.0f };
            float secondWeight{};
        };

        std::mutex lifecycleMutex;
        std::atomic<bool> initialized{};
        std::uintptr_t moduleBase{};
        std::uintptr_t skySingletonCell{};
        std::uintptr_t tesSingletonCell{};
        GetCurrentCell getCurrentCell{};
        ResolveCellGodrays resolveCellGodrays{};

        [[nodiscard]] bool plausiblePointer(
            std::uintptr_t address,
            std::size_t size) noexcept
        {
            constexpr std::uintptr_t minimumUserAddress = 0x10000;
            constexpr std::uintptr_t maximumUserAddress =
                0x00007FFFFFFFFFFF;
            return address >= minimumUserAddress &&
                address <= maximumUserAddress &&
                size != 0 &&
                address <= maximumUserAddress - (size - 1);
        }

        [[nodiscard]] bool readMemory(
            std::uintptr_t address,
            void* destination,
            std::size_t size) noexcept
        {
            if (!destination || !plausiblePointer(address, size)) {
                return false;
            }
            SIZE_T bytesRead{};
            return ReadProcessMemory(
                       GetCurrentProcess(),
                       reinterpret_cast<const void*>(address),
                       destination,
                       size,
                       &bytesRead) != FALSE &&
                bytesRead == size;
        }

        [[nodiscard]] bool finiteValue(float value) noexcept
        {
            return std::isfinite(value) &&
                std::fabs(value) <= maximumMagnitude;
        }

        template <std::size_t Size>
        [[nodiscard]] bool verifyIdentity(
            const char* name,
            std::uintptr_t rva,
            const std::array<std::uint8_t, Size>& expected) noexcept
        {
            if (runtime::matchesProcessBytes(moduleBase + rva, expected)) {
                return true;
            }
            logging::critical(
                "FO4VR Godrays-data identity '{}' failed at 0x{:X}.",
                name,
                moduleBase + rva);
            return false;
        }

        [[nodiscard]] bool verifyRuntimeIdentities() noexcept
        {
            return
                verifyIdentity("Sky singleton", skySingletonIdentityRva,
                    skySingletonIdentity) &&
                verifyIdentity("Sky constructor", skyConstructorIdentityRva,
                    skyConstructorIdentity) &&
                verifyIdentity("Sky time", skyTimeIdentityRva,
                    skyTimeIdentity) &&
                verifyIdentity("Sky current weather",
                    skyCurrentWeatherIdentityRva,
                    skyCurrentWeatherIdentity) &&
                verifyIdentity("Sky blend", skyBlendIdentityRva,
                    skyBlendIdentity) &&
                verifyIdentity("Sky outgoing weather",
                    skyOutgoingWeatherIdentityRva,
                    skyOutgoingWeatherIdentity) &&
                verifyIdentity("TES current cell", getCurrentCellRva,
                    getCurrentCellIdentity) &&
                verifyIdentity("TES singleton use",
                    tesSingletonUseIdentityRva,
                    tesSingletonUseIdentity) &&
                verifyIdentity("cell Godrays resolver",
                    cellGodraysResolverRva,
                    cellGodraysResolverIdentity) &&
                verifyIdentity("weather Godrays slots",
                    weatherResolveSlotsIdentityRva,
                    weatherResolveSlotsIdentity) &&
                verifyIdentity("weather Godrays cast",
                    weatherResolveGodraysIdentityRva,
                    weatherResolveGodraysIdentity) &&
                verifyIdentity("BGSGodRays constructor",
                    godraysConstructorIdentityRva,
                    godraysConstructorIdentity) &&
                verifyIdentity("begin sunrise cache",
                    beginSunriseIdentityRva,
                    beginSunriseIdentity) &&
                verifyIdentity("sunrise end cache",
                    sunriseEndIdentityRva,
                    sunriseEndIdentity) &&
                verifyIdentity("sunset begin cache",
                    sunsetBeginIdentityRva,
                    sunsetBeginIdentity) &&
                verifyIdentity("end sunset cache",
                    endSunsetIdentityRva,
                    endSunsetIdentity);
        }

        [[nodiscard]] bool readBoundaries(
            std::array<float, 4>& output) noexcept
        {
            const std::array<std::uintptr_t, 4> addresses{
                moduleBase + beginSunriseCacheRva,
                moduleBase + sunriseEndCacheRva,
                moduleBase + sunsetBeginCacheRva,
                moduleBase + endSunsetCacheRva
            };
            for (std::size_t index = 0; index < output.size(); ++index) {
                if (!readMemory(
                        addresses[index],
                        std::addressof(output[index]),
                        sizeof(output[index])) ||
                    !finiteValue(output[index])) {
                    return false;
                }
            }
            return output[0] >= 0.0f &&
                output[0] < output[1] &&
                output[1] <= output[2] &&
                output[2] < output[3] &&
                output[3] <= 24.0f;
        }

        [[nodiscard]] TimeBlend selectTimeBlend(
            float gameHour,
            const std::array<float, 4>& boundaries) noexcept
        {
            const auto selectTransition = [gameHour](
                                              float begin,
                                              float end,
                                              const std::array<std::uint32_t, 5>& slots) {
                TimeBlend result;
                const auto segment = (end - begin) * quarter;
                auto segmentEnd = begin + segment;
                for (std::size_t index = 0; index < 4; ++index) {
                    if (gameHour < segmentEnd || index == 3) {
                        result.firstSlot = slots[index];
                        result.secondSlot = slots[index + 1];
                        result.firstWeight = (segmentEnd - gameHour) / segment;
                        result.secondWeight = 1.0f - result.firstWeight;
                        return result;
                    }
                    segmentEnd += segment;
                }
                return result;
            };

            if (gameHour > boundaries[0] && gameHour < boundaries[1]) {
                return selectTransition(
                    boundaries[0],
                    boundaries[1],
                    { 3, 4, 0, 5, 1 });
            }
            if (gameHour >= boundaries[1] && gameHour <= boundaries[2]) {
                return { 1, 1, 1.0f, 0.0f };
            }
            if (gameHour > boundaries[2] && gameHour < boundaries[3]) {
                return selectTransition(
                    boundaries[2],
                    boundaries[3],
                    { 1, 6, 2, 7, 3 });
            }
            return { 3, 3, 1.0f, 0.0f };
        }

        [[nodiscard]] bool readGodraysForm(
            std::uintptr_t address,
            GodraysFormFields& output) noexcept
        {
            if (!readMemory(address, std::addressof(output), sizeof(output)) ||
                output.vtable != moduleBase + godraysVtableRva ||
                output.formType != godraysFormType) {
                return false;
            }
            const auto* values = output.colorAir.data();
            for (std::size_t index = 0;
                 index < godraysDataFloatCount;
                 ++index) {
                if (!finiteValue(values[index])) {
                    return false;
                }
            }
            return true;
        }

        void applyDefault(
            float weight,
            GodraysDataSnapshot& output) noexcept
        {
            for (std::size_t index = 0; index < output.medium.size(); ++index) {
                output.medium[index] += defaultMedium[index] * weight;
            }
            output.intensity += weight;
            output.usedDefaultParameters = true;
            ++output.defaultContributions;
        }

        void applyGodraysForm(
            const GodraysFormFields& form,
            float weight,
            GodraysDataSnapshot& output) noexcept
        {
            for (std::size_t index = 0; index < 3; ++index) {
                output.medium[index] += scatteringConversion[index] *
                    form.scatteringScale * weight;
                output.medium[index + 3] += form.emission[index] *
                    form.emissionMultiplier * weight;
                output.medium[index + 6] += form.extinction[index] *
                    form.extinctionMultiplier * weight;
            }
            output.medium[9] += form.phaseForward * weight;
            output.medium[10] += form.phaseBack * weight;
            output.intensity += form.intensity * weight;
            ++output.resolvedContributions;
        }

        [[nodiscard]] bool accumulateWeatherContribution(
            std::uintptr_t weather,
            std::uint32_t slot,
            float weight,
            std::size_t contributionIndex,
            GodraysDataSnapshot& output) noexcept
        {
            output.contributionWeights[contributionIndex] = weight;
            if (weight <= 0.0f) {
                return true;
            }
            if (slot >= weatherGodraysSlotCount) {
                return false;
            }
            if (weather == 0) {
                applyDefault(weight, output);
                return true;
            }
            if (!plausiblePointer(
                    weather,
                    weatherGodraysSlotsOffset +
                        weatherGodraysSlotCount * sizeof(std::uintptr_t))) {
                return false;
            }

            std::uintptr_t godraysForm{};
            if (!readMemory(
                    weather + weatherGodraysSlotsOffset +
                        slot * sizeof(std::uintptr_t),
                    std::addressof(godraysForm),
                    sizeof(godraysForm))) {
                return false;
            }
            output.weatherGodrays[contributionIndex] = godraysForm;
            if (godraysForm == 0) {
                applyDefault(weight, output);
                return true;
            }

            GodraysFormFields form;
            if (!readGodraysForm(godraysForm, form)) {
                return false;
            }
            applyGodraysForm(form, weight, output);
            return true;
        }
    }

    bool initializeGodraysDataDiagnostic() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        if (initialized.load(std::memory_order_acquire)) {
            return true;
        }
        if (!REL::Module::IsVR() ||
            REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72) {
            return false;
        }

        moduleBase = REL::Module::get().base();
        if (!verifyRuntimeIdentities()) {
            moduleBase = 0;
            return false;
        }

        skySingletonCell = moduleBase + skySingletonCellRva;
        tesSingletonCell = moduleBase + tesSingletonCellRva;
        getCurrentCell = reinterpret_cast<GetCurrentCell>(
            moduleBase + getCurrentCellRva);
        resolveCellGodrays = reinterpret_cast<ResolveCellGodrays>(
            moduleBase + cellGodraysResolverRva);
        initialized.store(true, std::memory_order_release);
        logging::info(
            "Initialized exact FO4VR Godrays-data diagnostic: SkyCell=0x{:X}, TESCell=0x{:X}, currentCell=0x{:X}, cellResolver=0x{:X}, GDRYVtable=0x{:X}.",
            skySingletonCell,
            tesSingletonCell,
            reinterpret_cast<std::uintptr_t>(getCurrentCell),
            reinterpret_cast<std::uintptr_t>(resolveCellGodrays),
            moduleBase + godraysVtableRva);
        return true;
    }

    GodraysDataSnapshot captureGodraysDataSnapshot() noexcept
    {
        GodraysDataSnapshot output;
        output.initialized = initialized.load(std::memory_order_acquire);
        if (!output.initialized) {
            return output;
        }

        if (!readMemory(
                skySingletonCell,
                std::addressof(output.sky),
                sizeof(output.sky)) ||
            output.sky == 0) {
            output.status = GodraysDataStatus::skyUnavailable;
            return output;
        }

        SkyFields sky;
        if (!readMemory(output.sky + 0x40, std::addressof(sky), sizeof(sky))) {
            output.status = GodraysDataStatus::invalidSkyState;
            return output;
        }
        output.currentWeather = sky.currentWeather;
        output.outgoingWeather = sky.outgoingWeather;
        output.gameHour = sky.gameHour;
        output.weatherBlend = sky.weatherBlend;
        output.skyMode = sky.mode;
        output.skyFlags = sky.flags;
        output.boundaryCachesFresh =
            (sky.flags & boundaryCacheDirtyMask) == 0;
        if (!output.boundaryCachesFresh) {
            output.status = GodraysDataStatus::boundaryCachesDirty;
            return output;
        }
        if (!finiteValue(output.gameHour) ||
            output.gameHour < 0.0f || output.gameHour > 24.0f ||
            !finiteValue(output.weatherBlend) ||
            output.weatherBlend < 0.0f || output.weatherBlend > 1.0f ||
            output.skyMode > 5 ||
            !readBoundaries(output.timeBoundaries)) {
            output.status = GodraysDataStatus::invalidSkyState;
            return output;
        }

        if (!readMemory(
                tesSingletonCell,
                std::addressof(output.tes),
                sizeof(output.tes)) ||
            output.tes == 0) {
            output.status = GodraysDataStatus::tesUnavailable;
            return output;
        }
        output.cell = getCurrentCell(output.tes);
        output.usedCellPath =
            output.cell != 0 && output.skyMode != cellBypassSkyMode;
        if (output.usedCellPath) {
            output.cellGodrays = resolveCellGodrays(output.cell);
            output.cellOverridePresent = output.cellGodrays != 0;
            if (output.cellGodrays == 0) {
                applyDefault(1.0f, output);
            } else {
                GodraysFormFields form;
                if (!readGodraysForm(output.cellGodrays, form)) {
                    output.status = GodraysDataStatus::invalidGodraysForm;
                    return output;
                }
                applyGodraysForm(form, 1.0f, output);
            }
            output.valid = true;
            output.status = GodraysDataStatus::valid;
            return output;
        }

        const auto time = selectTimeBlend(
            output.gameHour,
            output.timeBoundaries);
        output.firstTimeSlot = time.firstSlot;
        output.secondTimeSlot = time.secondSlot;
        output.firstTimeWeight = time.firstWeight;
        output.secondTimeWeight = time.secondWeight;
        const std::array<std::uintptr_t, 2> weather{
            output.currentWeather,
            output.outgoingWeather
        };
        const std::array<float, 2> weatherWeight{
            output.weatherBlend,
            1.0f - output.weatherBlend
        };
        const std::array<std::uint32_t, 2> slots{
            time.firstSlot,
            time.secondSlot
        };
        const std::array<float, 2> timeWeight{
            time.firstWeight,
            time.secondWeight
        };

        std::size_t contributionIndex{};
        for (std::size_t weatherIndex = 0;
             weatherIndex < weather.size();
             ++weatherIndex) {
            for (std::size_t timeIndex = 0;
                 timeIndex < slots.size();
                 ++timeIndex) {
                const auto weight =
                    weatherWeight[weatherIndex] * timeWeight[timeIndex];
                if (!accumulateWeatherContribution(
                        weather[weatherIndex],
                        slots[timeIndex],
                        weight,
                        contributionIndex,
                        output)) {
                    output.status = GodraysDataStatus::invalidGodraysForm;
                    return output;
                }
                ++contributionIndex;
            }
        }

        output.valid = true;
        output.status = GodraysDataStatus::valid;
        return output;
    }

    const char* godraysDataStatusName(GodraysDataStatus status) noexcept
    {
        switch (status) {
        case GodraysDataStatus::uninitialized:
            return "uninitialized";
        case GodraysDataStatus::skyUnavailable:
            return "sky-unavailable";
        case GodraysDataStatus::tesUnavailable:
            return "tes-unavailable";
        case GodraysDataStatus::boundaryCachesDirty:
            return "boundary-caches-dirty";
        case GodraysDataStatus::invalidSkyState:
            return "invalid-sky-state";
        case GodraysDataStatus::invalidGodraysForm:
            return "invalid-godrays-form";
        case GodraysDataStatus::valid:
            return "valid";
        default:
            return "unknown";
        }
    }
}
