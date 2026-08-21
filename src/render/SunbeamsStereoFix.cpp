#include "PCH.h"

#include "render/SunbeamsStereoFix.h"

#include "render/SunbeamsStereoShaders.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstring>
#include <mutex>

namespace godrays::render
{
    namespace
    {
        constexpr std::size_t stockSunbeamsPixelShaderSize = 984;
        constexpr std::array<std::uint32_t, 4>
            stockSunbeamsPixelShaderChecksum{
                0x49DDA6DC,
                0x06867B4F,
                0xEC9E571F,
                0xF250865B};
        constexpr std::uint64_t stockSunbeamsPixelShaderFnv1a =
            0x08F64FA7FA0F242A;
        constexpr std::uint64_t fnv1aOffsetBasis =
            14695981039346656037ull;
        constexpr std::uint64_t fnv1aPrime = 1099511628211ull;

        struct SunbeamsStereoFixState
        {
            std::mutex preparationMutex;
            std::mutex shaderOwnerMutex;
            Microsoft::WRL::ComPtr<ID3DBlob> replacementBytecode;
            Microsoft::WRL::ComPtr<ID3DBlob> diagnosticBytecode;
            Microsoft::WRL::ComPtr<ID3DBlob> nativeCompositeBytecode;
            Microsoft::WRL::ComPtr<ID3D11PixelShader>
                replacementShaderOwner;
            Microsoft::WRL::ComPtr<ID3D11PixelShader>
                nativeCompositeShaderOwner;
            std::atomic<bool> preparationAttempted{};
            std::atomic<bool> replacementReady{};
            std::atomic<bool> replacementEnabled{};
            std::atomic<std::int32_t> compileResult{E_PENDING};
            std::atomic<const void*> publishedBytecode{};
            std::atomic<std::size_t> publishedBytecodeLength{};
            std::atomic<const void*> publishedDiagnosticBytecode{};
            std::atomic<std::size_t> publishedDiagnosticBytecodeLength{};
            std::atomic<const void*> publishedNativeCompositeBytecode{};
            std::atomic<std::size_t>
                publishedNativeCompositeBytecodeLength{};
            std::atomic<ID3D11PixelShader*> replacementShader{};
            std::atomic<ID3D11PixelShader*> nativeCompositeShader{};
            std::atomic<std::int32_t>
                nativeCompositeCompileResult{E_PENDING};
            std::atomic<std::uint64_t> stockMatches{};
            std::atomic<std::uint64_t> replacementAttempts{};
            std::atomic<std::uint64_t> replacementCreations{};
            std::atomic<std::uint64_t> replacementCreationFailures{};
            std::atomic<std::uint64_t> stockFallbacks{};
            std::atomic<std::uint64_t> stockFallbackFailures{};
            std::atomic<std::uint64_t>
                nativeCompositeCreationAttempts{};
            std::atomic<std::uint64_t> nativeCompositeCreations{};
            std::atomic<std::uint64_t>
                nativeCompositeCreationFailures{};
            std::atomic<std::uint64_t> nativeCompositeBindings{};
            std::atomic<std::uint64_t>
                nativeCompositeFallbackBindings{};
            std::atomic<bool> firstCreationLogged{};
            std::atomic<bool> firstFallbackLogged{};
            std::atomic<bool> firstNativeCompositeCreationLogged{};
            std::atomic<bool> firstNativeCompositeFailureLogged{};
            std::atomic<bool> firstNativeCompositeFallbackLogged{};
        };

        [[nodiscard]] SunbeamsStereoFixState& state() noexcept
        {
            static SunbeamsStereoFixState value;
            return value;
        }

        [[nodiscard]] std::uint64_t fnv1a(
            const void* bytecode,
            const std::size_t bytecodeLength) noexcept
        {
            auto result = fnv1aOffsetBasis;
            const auto* bytes = static_cast<const std::uint8_t*>(bytecode);
            for (std::size_t index = 0; index < bytecodeLength; ++index) {
                result ^= bytes[index];
                result *= fnv1aPrime;
            }
            return result;
        }

        [[nodiscard]] bool matchesStockSunbeamsPixelShader(
            const void* bytecode,
            const std::size_t bytecodeLength) noexcept
        {
            if (!bytecode ||
                bytecodeLength != stockSunbeamsPixelShaderSize) {
                return false;
            }

            const auto* bytes = static_cast<const std::uint8_t*>(bytecode);
            if (std::memcmp(bytes, "DXBC", 4) != 0 ||
                std::memcmp(
                    bytes + 4,
                    stockSunbeamsPixelShaderChecksum.data(),
                    sizeof(stockSunbeamsPixelShaderChecksum)) != 0) {
                return false;
            }
            return fnv1a(bytecode, bytecodeLength) ==
                stockSunbeamsPixelShaderFnv1a;
        }
    }

    bool prepareSunbeamsStereoFix() noexcept
    {
        auto& fix = state();
        std::scoped_lock lock(fix.preparationMutex);
        if (fix.preparationAttempted.exchange(
                true,
                std::memory_order_acq_rel)) {
            return fix.replacementReady.load(std::memory_order_acquire);
        }

        Microsoft::WRL::ComPtr<ID3DBlob> bytecode;
        Microsoft::WRL::ComPtr<ID3DBlob> errors;
        const auto result = D3DCompile(
            sunbeams_stereo_shaders::pixel,
            std::strlen(sunbeams_stereo_shaders::pixel),
            "FO4VRGodraysRetainedSunbeamsStereoPS",
            nullptr,
            nullptr,
            "main",
            "ps_5_0",
            D3DCOMPILE_ENABLE_STRICTNESS |
                D3DCOMPILE_WARNINGS_ARE_ERRORS |
                D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0,
            bytecode.GetAddressOf(),
            errors.GetAddressOf());
        fix.compileResult.store(result, std::memory_order_relaxed);
        if (FAILED(result) || !bytecode || bytecode->GetBufferSize() == 0) {
            const auto* detail = errors ?
                static_cast<const char*>(errors->GetBufferPointer()) :
                "no compiler diagnostics";
            logging::critical(
                "Retained Sunbeams stereo pixel shader compilation failed: result=0x{:08X}, detail={}",
                static_cast<std::uint32_t>(result),
                detail);
            return false;
        }

        fix.replacementBytecode = std::move(bytecode);
        fix.publishedBytecodeLength.store(
            fix.replacementBytecode->GetBufferSize(),
            std::memory_order_relaxed);
        fix.publishedBytecode.store(
            fix.replacementBytecode->GetBufferPointer(),
            std::memory_order_relaxed);
        fix.replacementReady.store(true, std::memory_order_release);

        Microsoft::WRL::ComPtr<ID3DBlob> nativeCompositeBytecode;
        errors.Reset();
        const auto nativeCompositeResult = D3DCompile(
            sunbeams_stereo_shaders::nativeCompositePixel,
            std::strlen(
                sunbeams_stereo_shaders::nativeCompositePixel),
            "FO4VRGodraysNativeSunbeamsCompositePS",
            nullptr,
            nullptr,
            "main",
            "ps_5_0",
            D3DCOMPILE_ENABLE_STRICTNESS |
                D3DCOMPILE_WARNINGS_ARE_ERRORS |
                D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0,
            nativeCompositeBytecode.GetAddressOf(),
            errors.GetAddressOf());
        fix.nativeCompositeCompileResult.store(
            nativeCompositeResult,
            std::memory_order_relaxed);
        if (SUCCEEDED(nativeCompositeResult) &&
            nativeCompositeBytecode &&
            nativeCompositeBytecode->GetBufferSize() != 0) {
            fix.nativeCompositeBytecode =
                std::move(nativeCompositeBytecode);
            fix.publishedNativeCompositeBytecodeLength.store(
                fix.nativeCompositeBytecode->GetBufferSize(),
                std::memory_order_relaxed);
            fix.publishedNativeCompositeBytecode.store(
                fix.nativeCompositeBytecode->GetBufferPointer(),
                std::memory_order_release);
        } else {
            const auto* detail = errors ?
                static_cast<const char*>(errors->GetBufferPointer()) :
                "no compiler diagnostics";
            logging::error(
                "Native GFSDK Sunbeams final-composite shader compilation failed without disabling the retained correction: result=0x{:08X}, detail={}",
                static_cast<std::uint32_t>(nativeCompositeResult),
                detail);
        }

        Microsoft::WRL::ComPtr<ID3DBlob> diagnosticBytecode;
        errors.Reset();
        const auto diagnosticResult = D3DCompile(
            sunbeams_stereo_shaders::receiverDiagnosticCompute,
            std::strlen(
                sunbeams_stereo_shaders::receiverDiagnosticCompute),
            "FO4VRGodraysSunbeamsReceiverDiagnosticCS",
            nullptr,
            nullptr,
            "main",
            "cs_5_0",
            D3DCOMPILE_ENABLE_STRICTNESS |
                D3DCOMPILE_WARNINGS_ARE_ERRORS |
                D3DCOMPILE_OPTIMIZATION_LEVEL3,
            0,
            diagnosticBytecode.GetAddressOf(),
            errors.GetAddressOf());
        if (SUCCEEDED(diagnosticResult) && diagnosticBytecode &&
            diagnosticBytecode->GetBufferSize() != 0) {
            fix.diagnosticBytecode = std::move(diagnosticBytecode);
            fix.publishedDiagnosticBytecodeLength.store(
                fix.diagnosticBytecode->GetBufferSize(),
                std::memory_order_relaxed);
            fix.publishedDiagnosticBytecode.store(
                fix.diagnosticBytecode->GetBufferPointer(),
                std::memory_order_release);
        } else {
            const auto* detail = errors ?
                static_cast<const char*>(errors->GetBufferPointer()) :
                "no compiler diagnostics";
            logging::error(
                "Sunbeams receiver diagnostic compute shader compilation failed without disabling the visible correction: result=0x{:08X}, detail={}",
                static_cast<std::uint32_t>(diagnosticResult),
                detail);
        }
        logging::info(
            "Prepared exact-identity retained Sunbeams correction: stockBytes={}, replacementBytes={}, nativeCompositeBytes={}, diagnosticBytes={}, fallbackSamples=128, worldShadowSamples=32, opticalDistance=600, transitionRefinement=3.",
            stockSunbeamsPixelShaderSize,
            fix.replacementBytecode->GetBufferSize(),
            fix.publishedNativeCompositeBytecodeLength.load(
                std::memory_order_relaxed),
            fix.publishedDiagnosticBytecodeLength.load(
                std::memory_order_relaxed));
        return true;
    }

    void setSunbeamsStereoFixEnabled(const bool enabled) noexcept
    {
        auto& fix = state();
        const auto accepted = enabled &&
            fix.replacementReady.load(std::memory_order_acquire);
        fix.replacementEnabled.store(accepted, std::memory_order_release);
        logging::info(
            "Retained Sunbeams replacement activation changed: requested={}, enabled={}.",
            enabled,
            accepted);
    }

    SunbeamsPixelShaderSelection selectSunbeamsStereoPixelShader(
        const void* bytecode,
        const std::size_t bytecodeLength) noexcept
    {
        SunbeamsPixelShaderSelection selection{
            bytecode,
            bytecodeLength,
            false,
            false};
        auto& fix = state();
        if (!fix.replacementReady.load(std::memory_order_acquire) ||
            !fix.replacementEnabled.load(std::memory_order_acquire) ||
            !matchesStockSunbeamsPixelShader(bytecode, bytecodeLength)) {
            return selection;
        }

        fix.stockMatches.fetch_add(1, std::memory_order_relaxed);
        selection.stockMatched = true;
        selection.bytecode = fix.publishedBytecode.load(
            std::memory_order_relaxed);
        selection.bytecodeLength = fix.publishedBytecodeLength.load(
            std::memory_order_relaxed);
        selection.replacementSelected = selection.bytecode &&
            selection.bytecodeLength != 0;
        if (selection.replacementSelected) {
            fix.replacementAttempts.fetch_add(1, std::memory_order_relaxed);
        }
        return selection;
    }

    void recordSunbeamsStereoPixelShaderCreation(
        const SunbeamsPixelShaderSelection& selection,
        const std::int32_t replacementResult,
        const bool stockFallbackAttempted,
        const std::int32_t finalResult,
        ID3D11PixelShader* finalShader) noexcept
    {
        if (!selection.replacementSelected) {
            return;
        }

        auto& fix = state();
        if (replacementResult >= 0 && finalShader) {
            {
                std::scoped_lock lock(fix.shaderOwnerMutex);
                fix.replacementShaderOwner = finalShader;
                fix.replacementShader.store(
                    finalShader,
                    std::memory_order_release);
            }
            fix.replacementCreations.fetch_add(1, std::memory_order_relaxed);
            if (!fix.firstCreationLogged.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                logging::info(
                    "Replaced stock ImageSpace[126] retained Sunbeams pixel shader with eye-local stereo bytecode.");
            }
            return;
        }

        fix.replacementCreationFailures.fetch_add(
            1,
            std::memory_order_relaxed);
        if (stockFallbackAttempted) {
            fix.stockFallbacks.fetch_add(1, std::memory_order_relaxed);
            if (finalResult < 0) {
                fix.stockFallbackFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
        }
        if (!fix.firstFallbackLogged.exchange(
                true,
                std::memory_order_acq_rel)) {
            logging::critical(
                "Retained Sunbeams stereo shader creation failed (replacement=0x{:08X}); stock fallback attempted={}, final=0x{:08X}.",
                static_cast<std::uint32_t>(replacementResult),
                stockFallbackAttempted,
                static_cast<std::uint32_t>(finalResult));
        }
    }

    bool isSunbeamsStereoPixelShader(
        ID3D11PixelShader* shader) noexcept
    {
        return shader && shader == state().replacementShader.load(
            std::memory_order_acquire);
    }

    SunbeamsDiagnosticShaderBytecode
        acquireSunbeamsDiagnosticShaderBytecode() noexcept
    {
        const auto& fix = state();
        const auto* bytecode = fix.publishedDiagnosticBytecode.load(
            std::memory_order_acquire);
        const auto bytecodeLength =
            fix.publishedDiagnosticBytecodeLength.load(
                std::memory_order_relaxed);
        return {
            bytecode,
            bytecode ? bytecodeLength : 0
        };
    }

    SunbeamsNativeCompositeBytecode
        acquireSunbeamsNativeCompositeBytecode() noexcept
    {
        const auto& fix = state();
        const auto* bytecode =
            fix.publishedNativeCompositeBytecode.load(
                std::memory_order_acquire);
        const auto bytecodeLength =
            fix.publishedNativeCompositeBytecodeLength.load(
                std::memory_order_relaxed);
        return {
            bytecode,
            bytecode ? bytecodeLength : 0
        };
    }

    void recordSunbeamsNativeCompositeCreation(
        const std::int32_t result,
        ID3D11PixelShader* shader) noexcept
    {
        auto& fix = state();
        fix.nativeCompositeCreationAttempts.fetch_add(
            1,
            std::memory_order_relaxed);
        if (result >= 0 && shader) {
            Microsoft::WRL::ComPtr<ID3D11PixelShader> previousOwner;
            {
                std::scoped_lock lock(fix.shaderOwnerMutex);
                previousOwner =
                    std::move(fix.nativeCompositeShaderOwner);
                fix.nativeCompositeShaderOwner = shader;
                fix.nativeCompositeShader.store(
                    shader,
                    std::memory_order_release);
            }
            fix.nativeCompositeCreations.fetch_add(
                1,
                std::memory_order_relaxed);
            if (!fix.firstNativeCompositeCreationLogged.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                logging::info(
                    "Created the native GFSDK Sunbeams final-composite pixel shader; matching frames will sample the plugin-owned eye outputs at ImageSpace[126].");
            }
            return;
        }

        fix.nativeCompositeCreationFailures.fetch_add(
            1,
            std::memory_order_relaxed);
        if (!fix.firstNativeCompositeFailureLogged.exchange(
                true,
                std::memory_order_acq_rel)) {
            logging::critical(
                "Native GFSDK Sunbeams final-composite pixel shader creation failed: result=0x{:08X}. The retained correction remains active.",
                static_cast<std::uint32_t>(result));
        }
    }

    ID3D11PixelShader* selectSunbeamsNativeCompositePixelShader(
        ID3D11PixelShader* retainedShader) noexcept
    {
        if (!isSunbeamsStereoPixelShader(retainedShader)) {
            return retainedShader;
        }
        auto& fix = state();
        auto* const nativeComposite = fix.nativeCompositeShader.load(
            std::memory_order_acquire);
        if (nativeComposite) {
            fix.nativeCompositeBindings.fetch_add(
                1,
                std::memory_order_relaxed);
            return nativeComposite;
        }

        fix.nativeCompositeFallbackBindings.fetch_add(
            1,
            std::memory_order_relaxed);
        if (!fix.firstNativeCompositeFallbackLogged.exchange(
                true,
                std::memory_order_acq_rel)) {
            logging::critical(
                "Native GFSDK frame ownership could not bind the Sunbeams final-composite shader. The retained correction remains active.");
        }
        return retainedShader;
    }

    bool isSunbeamsNativeCompositePixelShader(
        ID3D11PixelShader* shader) noexcept
    {
        return shader && shader == state().nativeCompositeShader.load(
            std::memory_order_acquire);
    }

    SunbeamsStereoFixSnapshot sunbeamsStereoFixSnapshot() noexcept
    {
        const auto& fix = state();
        return {
            fix.preparationAttempted.load(std::memory_order_acquire),
            fix.replacementReady.load(std::memory_order_acquire),
            fix.replacementEnabled.load(std::memory_order_acquire),
            fix.compileResult.load(std::memory_order_relaxed),
            fix.publishedBytecodeLength.load(std::memory_order_relaxed),
            fix.stockMatches.load(std::memory_order_relaxed),
            fix.replacementAttempts.load(std::memory_order_relaxed),
            fix.replacementCreations.load(std::memory_order_relaxed),
            fix.replacementCreationFailures.load(
                std::memory_order_relaxed),
            fix.stockFallbacks.load(std::memory_order_relaxed),
            fix.stockFallbackFailures.load(std::memory_order_relaxed),
            fix.nativeCompositeCompileResult.load(
                std::memory_order_relaxed),
            fix.publishedNativeCompositeBytecodeLength.load(
                std::memory_order_relaxed),
            fix.nativeCompositeCreationAttempts.load(
                std::memory_order_relaxed),
            fix.nativeCompositeCreations.load(
                std::memory_order_relaxed),
            fix.nativeCompositeCreationFailures.load(
                std::memory_order_relaxed),
            fix.nativeCompositeBindings.load(
                std::memory_order_relaxed),
            fix.nativeCompositeFallbackBindings.load(
                std::memory_order_relaxed)};
    }
}
