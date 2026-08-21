#pragma once

#include <cstddef>
#include <cstdint>

struct ID3D11PixelShader;

namespace godrays::render
{
    struct SunbeamsPixelShaderSelection
    {
        const void* bytecode{};
        std::size_t bytecodeLength{};
        bool stockMatched{};
        bool replacementSelected{};
    };

    struct SunbeamsDiagnosticShaderBytecode
    {
        const void* bytecode{};
        std::size_t bytecodeLength{};
    };

    struct SunbeamsNativePassThroughBytecode
    {
        const void* bytecode{};
        std::size_t bytecodeLength{};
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
        std::int32_t nativePassThroughCompileResult{};
        std::size_t nativePassThroughBytecodeLength{};
        std::uint64_t nativePassThroughCreationAttempts{};
        std::uint64_t nativePassThroughCreations{};
        std::uint64_t nativePassThroughCreationFailures{};
        std::uint64_t nativePassThroughBindings{};
        std::uint64_t nativePassThroughFallbackBindings{};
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
        std::int32_t finalResult,
        ID3D11PixelShader* finalShader) noexcept;
    [[nodiscard]] bool isSunbeamsStereoPixelShader(
        ID3D11PixelShader* shader) noexcept;
    [[nodiscard]] SunbeamsDiagnosticShaderBytecode
        acquireSunbeamsDiagnosticShaderBytecode() noexcept;
    [[nodiscard]] SunbeamsNativePassThroughBytecode
        acquireSunbeamsNativePassThroughBytecode() noexcept;
    void recordSunbeamsNativePassThroughCreation(
        std::int32_t result,
        ID3D11PixelShader* shader) noexcept;
    [[nodiscard]] ID3D11PixelShader*
        selectSunbeamsNativeHandoffPixelShader(
            ID3D11PixelShader* retainedShader) noexcept;
    [[nodiscard]] SunbeamsStereoFixSnapshot
        sunbeamsStereoFixSnapshot() noexcept;
}
