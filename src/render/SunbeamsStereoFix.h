#pragma once

#include <cstddef>
#include <cstdint>

namespace godrays::render
{
    struct SunbeamsPixelShaderSelection
    {
        const void* bytecode{};
        std::size_t bytecodeLength{};
        bool stockMatched{};
        bool replacementSelected{};
    };

    struct SunbeamsStereoFixSnapshot
    {
        bool preparationAttempted{};
        bool replacementReady{};
        bool replacementEnabled{};
        std::int32_t compileResult{};
        std::size_t replacementBytecodeLength{};
        std::uint64_t stockMatches{};
        std::uint64_t replacementAttempts{};
        std::uint64_t replacementCreations{};
        std::uint64_t replacementCreationFailures{};
        std::uint64_t stockFallbacks{};
        std::uint64_t stockFallbackFailures{};
    };

    [[nodiscard]] bool prepareSunbeamsStereoFix() noexcept;
    void setSunbeamsStereoFixEnabled(bool enabled) noexcept;
    [[nodiscard]] SunbeamsPixelShaderSelection
        selectSunbeamsStereoPixelShader(
            const void* bytecode,
            std::size_t bytecodeLength) noexcept;
    void recordSunbeamsStereoPixelShaderCreation(
        const SunbeamsPixelShaderSelection& selection,
        std::int32_t replacementResult,
        bool stockFallbackAttempted,
        std::int32_t finalResult) noexcept;
    [[nodiscard]] SunbeamsStereoFixSnapshot
        sunbeamsStereoFixSnapshot() noexcept;
}
