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

    struct SunbeamsNativeCompositeBytecode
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
        std::int32_t nativeCompositeCompileResult{};
        std::size_t nativeCompositeBytecodeLength{};
        std::uint64_t nativeCompositeCreationAttempts{};
        std::uint64_t nativeCompositeCreations{};
        std::uint64_t nativeCompositeCreationFailures{};
        std::uint64_t nativeCompositeBindings{};
        std::uint64_t nativeCompositeFallbackBindings{};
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
    [[nodiscard]] SunbeamsNativeCompositeBytecode
        acquireSunbeamsNativeCompositeBytecode() noexcept;
    void recordSunbeamsNativeCompositeCreation(
        std::int32_t result,
        ID3D11PixelShader* shader) noexcept;
    [[nodiscard]] ID3D11PixelShader*
        selectSunbeamsNativeCompositePixelShader(
            ID3D11PixelShader* retainedShader) noexcept;
    [[nodiscard]] bool isSunbeamsNativeCompositePixelShader(
        ID3D11PixelShader* shader) noexcept;
    [[nodiscard]] SunbeamsStereoFixSnapshot
        sunbeamsStereoFixSnapshot() noexcept;
}
