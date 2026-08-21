#include "render/SunbeamsStereoShaders.h"
#include "render/GfsdkLateCompositeShaders.h"

#include <d3d11shader.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <cmath>
#include <cstring>
#include <iostream>

namespace
{
    [[nodiscard]] bool validatePackedEyeRay(
        const float packedPixelX,
        const float packedPixelY,
        const float sunLocalX,
        const float sunLocalY,
        const bool rightEye,
        const bool sourceMustRemainInsideEye)
    {
        constexpr float epsilon = 0.00001f;
        constexpr unsigned sampleCount = 128;
        const float eyeBase = rightEye ? 0.5f : 0.0f;
        const float eyeMinX = eyeBase + epsilon;
        const float eyeMaxX = eyeBase + 0.5f - epsilon;
        const float eyeMinY = epsilon;
        const float eyeMaxY = 1.0f - epsilon;
        const float eyeLocalX = (packedPixelX - eyeBase) * 2.0f;
        const std::array<float, 2> rayToSource{
            (sunLocalX - eyeLocalX) * 0.5f,
            (1.0f - sunLocalY) - packedPixelY
        };
        float sampleExtent = 1.0f;
        if (rayToSource[0] > 0.0f) {
            sampleExtent = (std::min)(
                sampleExtent,
                (eyeMaxX - packedPixelX) / rayToSource[0]);
        } else if (rayToSource[0] < 0.0f) {
            sampleExtent = (std::min)(
                sampleExtent,
                (eyeMinX - packedPixelX) / rayToSource[0]);
        }
        if (rayToSource[1] > 0.0f) {
            sampleExtent = (std::min)(
                sampleExtent,
                (eyeMaxY - packedPixelY) / rayToSource[1]);
        } else if (rayToSource[1] < 0.0f) {
            sampleExtent = (std::min)(
                sampleExtent,
                (eyeMinY - packedPixelY) / rayToSource[1]);
        }
        sampleExtent = (std::clamp)(sampleExtent, 0.0f, 1.0f);
        const std::array<float, 2> step{
            rayToSource[0] * sampleExtent /
                static_cast<float>(sampleCount),
            rayToSource[1] * sampleExtent /
                static_cast<float>(sampleCount)
        };
        float sampleX = packedPixelX;
        float sampleY = packedPixelY;
        for (unsigned index = 0; index < sampleCount; ++index) {
            if (sampleX < eyeMinX - epsilon ||
                sampleX > eyeMaxX + epsilon ||
                sampleY < eyeMinY - epsilon ||
                sampleY > eyeMaxY + epsilon) {
                return false;
            }
            sampleX += step[0];
            sampleY += step[1];
        }
        const float sourceX = eyeBase + sunLocalX * 0.5f;
        const float sourceY = 1.0f - sunLocalY;
        const float expectedX = packedPixelX +
            rayToSource[0] * sampleExtent;
        const float expectedY = packedPixelY +
            rayToSource[1] * sampleExtent;
        if (std::abs(sampleX - expectedX) > epsilon ||
            std::abs(sampleY - expectedY) > epsilon ||
            sampleX < eyeMinX - epsilon ||
            sampleX > eyeMaxX + epsilon ||
            sampleY < eyeMinY - epsilon ||
            sampleY > eyeMaxY + epsilon) {
            return false;
        }
        if (sourceMustRemainInsideEye) {
            return std::abs(sampleX - sourceX) <= epsilon &&
                std::abs(sampleY - sourceY) <= epsilon;
        }
        const bool reachedBoundary =
            std::abs(sampleX - eyeMinX) <= epsilon ||
            std::abs(sampleX - eyeMaxX) <= epsilon ||
            std::abs(sampleY - eyeMinY) <= epsilon ||
            std::abs(sampleY - eyeMaxY) <= epsilon;
        return sampleExtent < 1.0f && reachedBoundary;
    }

    [[nodiscard]] bool validateDirectionalPackedEyeRay(
        const float packedPixelX,
        const float packedPixelY,
        const float sunParamsX,
        const float sunParamsY,
        const bool rightEye,
        std::array<float, 2>& normalizedRay)
    {
        constexpr float epsilon = 0.00001f;
        constexpr unsigned sampleCount = 128;
        const float eyeBase = rightEye ? 0.5f : 0.0f;
        const float eyeMinX = eyeBase + epsilon;
        const float eyeMaxX = eyeBase + 0.5f - epsilon;
        const float eyeMinY = epsilon;
        const float eyeMaxY = 1.0f - epsilon;
        if (sunParamsX <= 14.0f) {
            return false;
        }

        const std::array<float, 2> packedDirection{
            (sunParamsX - 16.0f) * 0.5f,
            -sunParamsY
        };
        const auto directionLength = std::hypot(
            packedDirection[0],
            packedDirection[1]);
        if (!std::isfinite(directionLength) || directionLength < epsilon) {
            return false;
        }
        normalizedRay = {
            packedDirection[0] / directionLength,
            packedDirection[1] / directionLength
        };

        float sampleExtent = 2.0f;
        if (normalizedRay[0] > 0.0f) {
            sampleExtent = (std::min)(
                sampleExtent,
                (eyeMaxX - packedPixelX) / normalizedRay[0]);
        } else if (normalizedRay[0] < 0.0f) {
            sampleExtent = (std::min)(
                sampleExtent,
                (eyeMinX - packedPixelX) / normalizedRay[0]);
        }
        if (normalizedRay[1] > 0.0f) {
            sampleExtent = (std::min)(
                sampleExtent,
                (eyeMaxY - packedPixelY) / normalizedRay[1]);
        } else if (normalizedRay[1] < 0.0f) {
            sampleExtent = (std::min)(
                sampleExtent,
                (eyeMinY - packedPixelY) / normalizedRay[1]);
        }
        sampleExtent = (std::clamp)(sampleExtent, 0.0f, 2.0f);
        const std::array<float, 2> step{
            normalizedRay[0] * sampleExtent /
                static_cast<float>(sampleCount),
            normalizedRay[1] * sampleExtent /
                static_cast<float>(sampleCount)
        };
        float sampleX = packedPixelX;
        float sampleY = packedPixelY;
        for (unsigned index = 0; index < sampleCount; ++index) {
            if (sampleX < eyeMinX - epsilon ||
                sampleX > eyeMaxX + epsilon ||
                sampleY < eyeMinY - epsilon ||
                sampleY > eyeMaxY + epsilon) {
                return false;
            }
            sampleX += step[0];
            sampleY += step[1];
        }
        const bool reachedBoundary =
            std::abs(sampleX - eyeMinX) <= epsilon ||
            std::abs(sampleX - eyeMaxX) <= epsilon ||
            std::abs(sampleY - eyeMinY) <= epsilon ||
            std::abs(sampleY - eyeMaxY) <= epsilon;
        return reachedBoundary;
    }

    [[nodiscard]] bool bindingMatches(
        ID3D11ShaderReflection* reflection,
        const char* name,
        const D3D_SHADER_INPUT_TYPE type,
        const unsigned slot)
    {
        D3D11_SHADER_INPUT_BIND_DESC binding{};
        return SUCCEEDED(reflection->GetResourceBindingDescByName(
                   name,
                   &binding)) &&
            binding.Type == type && binding.BindPoint == slot &&
            binding.BindCount == 1;
    }
}

int main()
{
    Microsoft::WRL::ComPtr<ID3DBlob> bytecode;
    Microsoft::WRL::ComPtr<ID3DBlob> errors;
    const auto compileResult = D3DCompile(
        godrays::render::sunbeams_stereo_shaders::pixel,
        std::strlen(godrays::render::sunbeams_stereo_shaders::pixel),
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
    if (FAILED(compileResult) || !bytecode) {
        std::cerr << "Sunbeams stereo shader compilation failed";
        if (errors) {
            std::cerr << ": "
                      << static_cast<const char*>(
                             errors->GetBufferPointer());
        }
        std::cerr << '\n';
        return 1;
    }

    Microsoft::WRL::ComPtr<ID3D11ShaderReflection> reflection;
    const auto reflectionResult = D3DReflect(
        bytecode->GetBufferPointer(),
        bytecode->GetBufferSize(),
        __uuidof(ID3D11ShaderReflection),
        reinterpret_cast<void**>(reflection.GetAddressOf()));
    if (FAILED(reflectionResult) || !reflection) {
        std::cerr << "Sunbeams stereo shader reflection failed\n";
        return 1;
    }

    auto* constants = reflection->GetConstantBufferByName(
        "ImageSpaceConstants");
    D3D11_SHADER_BUFFER_DESC constantDescription{};
    if (!constants || FAILED(constants->GetDesc(&constantDescription)) ||
        constantDescription.Size != 5 * sizeof(float) * 4) {
        std::cerr << "Sunbeams b2 layout is not five float4 registers\n";
        return 1;
    }
    auto* sunParams = constants->GetVariableByName("SunParams");
    D3D11_SHADER_VARIABLE_DESC sunParamsDescription{};
    if (!sunParams ||
        FAILED(sunParams->GetDesc(&sunParamsDescription)) ||
        sunParamsDescription.StartOffset != 3 * sizeof(float) * 4 ||
        sunParamsDescription.Size != sizeof(float) * 4) {
        std::cerr << "Sunbeams shared SunParams ABI changed\n";
        return 1;
    }
    auto* worldVolume = reflection->GetConstantBufferByName("WorldVolume");
    D3D11_SHADER_BUFFER_DESC worldVolumeDescription{};
    if (!worldVolume ||
        FAILED(worldVolume->GetDesc(&worldVolumeDescription)) ||
        worldVolumeDescription.Size != 48) {
        std::cerr << "Sunbeams b3 world-volume ABI changed\n";
        return 1;
    }
    if (!bindingMatches(
            reflection.Get(),
            "ImageSpaceConstants",
            D3D_SIT_CBUFFER,
            2) ||
        !bindingMatches(
            reflection.Get(),
            "Image",
            D3D_SIT_TEXTURE,
            0) ||
        !bindingMatches(
            reflection.Get(),
            "Normal",
            D3D_SIT_TEXTURE,
            1) ||
        !bindingMatches(
            reflection.Get(),
            "ImageSampler",
            D3D_SIT_SAMPLER,
            0) ||
        !bindingMatches(
            reflection.Get(),
            "NormalSampler",
            D3D_SIT_SAMPLER,
            1) ||
        !bindingMatches(
            reflection.Get(),
            "WorldVolume",
            D3D_SIT_CBUFFER,
            3) ||
        !bindingMatches(
            reflection.Get(),
            "NativeDFLight",
            D3D_SIT_CBUFFER,
            4) ||
        !bindingMatches(
            reflection.Get(),
            "NativeStereo",
            D3D_SIT_CBUFFER,
            5) ||
        !bindingMatches(
            reflection.Get(),
            "NativeCamera",
            D3D_SIT_CBUFFER,
            6) ||
        !bindingMatches(
            reflection.Get(),
            "SceneDepth",
            D3D_SIT_TEXTURE,
            2) ||
        !bindingMatches(
            reflection.Get(),
            "DirectionalShadow",
            D3D_SIT_TEXTURE,
            3) ||
        !bindingMatches(
            reflection.Get(),
            "ShadowComparison",
            D3D_SIT_SAMPLER,
            2)) {
        std::cerr << "Sunbeams shader resource ABI changed\n";
        return 1;
    }

    Microsoft::WRL::ComPtr<ID3DBlob> lateCompositeVertexBytecode;
    errors.Reset();
    const auto lateCompositeVertexCompileResult = D3DCompile(
        godrays::render::gfsdk_late_composite_shaders::vertex,
        std::strlen(
            godrays::render::gfsdk_late_composite_shaders::vertex),
        "FO4VRGodraysLateCompositeVS",
        nullptr,
        nullptr,
        "main",
        "vs_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS |
            D3DCOMPILE_WARNINGS_ARE_ERRORS |
            D3DCOMPILE_OPTIMIZATION_LEVEL3,
        0,
        lateCompositeVertexBytecode.GetAddressOf(),
        errors.GetAddressOf());
    if (FAILED(lateCompositeVertexCompileResult) ||
        !lateCompositeVertexBytecode) {
        std::cerr << "Late GFSDK composite vertex shader compilation failed";
        if (errors) {
            std::cerr << ": "
                      << static_cast<const char*>(
                             errors->GetBufferPointer());
        }
        std::cerr << '\n';
        return 1;
    }

    Microsoft::WRL::ComPtr<ID3DBlob> lateCompositePixelBytecode;
    errors.Reset();
    const auto lateCompositePixelCompileResult = D3DCompile(
        godrays::render::gfsdk_late_composite_shaders::pixel,
        std::strlen(
            godrays::render::gfsdk_late_composite_shaders::pixel),
        "FO4VRGodraysLateCompositePS",
        nullptr,
        nullptr,
        "main",
        "ps_5_0",
        D3DCOMPILE_ENABLE_STRICTNESS |
            D3DCOMPILE_WARNINGS_ARE_ERRORS |
            D3DCOMPILE_OPTIMIZATION_LEVEL3,
        0,
        lateCompositePixelBytecode.GetAddressOf(),
        errors.GetAddressOf());
    if (FAILED(lateCompositePixelCompileResult) ||
        !lateCompositePixelBytecode) {
        std::cerr << "Late GFSDK composite pixel shader compilation failed";
        if (errors) {
            std::cerr << ": "
                      << static_cast<const char*>(
                             errors->GetBufferPointer());
        }
        std::cerr << '\n';
        return 1;
    }

    Microsoft::WRL::ComPtr<ID3D11ShaderReflection>
        lateCompositeReflection;
    const auto lateCompositeReflectionResult = D3DReflect(
        lateCompositePixelBytecode->GetBufferPointer(),
        lateCompositePixelBytecode->GetBufferSize(),
        __uuidof(ID3D11ShaderReflection),
        reinterpret_cast<void**>(
            lateCompositeReflection.GetAddressOf()));
    if (FAILED(lateCompositeReflectionResult) ||
        !lateCompositeReflection ||
        !bindingMatches(
            lateCompositeReflection.Get(),
            "NativeEye0",
            D3D_SIT_TEXTURE,
            0) ||
        !bindingMatches(
            lateCompositeReflection.Get(),
            "NativeEye1",
            D3D_SIT_TEXTURE,
            1) ||
        !bindingMatches(
            lateCompositeReflection.Get(),
            "NativeInput0",
            D3D_SIT_TEXTURE,
            2) ||
        !bindingMatches(
            lateCompositeReflection.Get(),
            "NativeInput1",
            D3D_SIT_TEXTURE,
            3)) {
        std::cerr << "Late GFSDK composite resource ABI changed\n";
        return 1;
    }

    Microsoft::WRL::ComPtr<ID3DBlob> diagnosticBytecode;
    errors.Reset();
    const auto diagnosticCompileResult = D3DCompile(
        godrays::render::sunbeams_stereo_shaders::
            receiverDiagnosticCompute,
        std::strlen(
            godrays::render::sunbeams_stereo_shaders::
                receiverDiagnosticCompute),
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
    if (FAILED(diagnosticCompileResult) || !diagnosticBytecode) {
        std::cerr << "Sunbeams receiver diagnostic shader compilation failed";
        if (errors) {
            std::cerr << ": "
                      << static_cast<const char*>(
                             errors->GetBufferPointer());
        }
        std::cerr << '\n';
        return 1;
    }

    Microsoft::WRL::ComPtr<ID3D11ShaderReflection>
        diagnosticReflection;
    const auto diagnosticReflectionResult = D3DReflect(
        diagnosticBytecode->GetBufferPointer(),
        diagnosticBytecode->GetBufferSize(),
        __uuidof(ID3D11ShaderReflection),
        reinterpret_cast<void**>(
            diagnosticReflection.GetAddressOf()));
    if (FAILED(diagnosticReflectionResult) || !diagnosticReflection) {
        std::cerr << "Sunbeams receiver diagnostic reflection failed\n";
        return 1;
    }
    auto* diagnosticConstants =
        diagnosticReflection->GetConstantBufferByName("WorldVolume");
    D3D11_SHADER_BUFFER_DESC diagnosticConstantDescription{};
    if (!diagnosticConstants ||
        FAILED(diagnosticConstants->GetDesc(
            &diagnosticConstantDescription)) ||
        diagnosticConstantDescription.Size != 48) {
        std::cerr << "Sunbeams diagnostic constant ABI changed\n";
        return 1;
    }
    if (!bindingMatches(
            diagnosticReflection.Get(),
            "WorldVolume",
            D3D_SIT_CBUFFER,
            0) ||
        !bindingMatches(
            diagnosticReflection.Get(),
            "NativeDFLight",
            D3D_SIT_CBUFFER,
            1) ||
        !bindingMatches(
            diagnosticReflection.Get(),
            "NativeStereo",
            D3D_SIT_CBUFFER,
            2) ||
        !bindingMatches(
            diagnosticReflection.Get(),
            "NativeCamera",
            D3D_SIT_CBUFFER,
            3) ||
        !bindingMatches(
            diagnosticReflection.Get(),
            "SceneDepth",
            D3D_SIT_TEXTURE,
            0) ||
        !bindingMatches(
            diagnosticReflection.Get(),
            "DirectionalShadow",
            D3D_SIT_TEXTURE,
            1) ||
        !bindingMatches(
            diagnosticReflection.Get(),
            "ShadowComparison",
            D3D_SIT_SAMPLER,
            0) ||
        !bindingMatches(
            diagnosticReflection.Get(),
            "Results",
            D3D_SIT_UAV_RWSTRUCTURED,
            0)) {
        std::cerr << "Sunbeams receiver diagnostic resource ABI changed\n";
        return 1;
    }
    unsigned threadGroupX{};
    unsigned threadGroupY{};
    unsigned threadGroupZ{};
    const auto threadCount = diagnosticReflection->GetThreadGroupSize(
        &threadGroupX,
        &threadGroupY,
        &threadGroupZ);
    if (threadCount != 8 || threadGroupX != 8 || threadGroupY != 1 ||
        threadGroupZ != 1) {
        std::cerr << "Sunbeams receiver diagnostic dispatch ABI changed\n";
        return 1;
    }

    constexpr std::array<float, 5> localCoordinates{
        0.01f,
        0.17f,
        0.5f,
        0.83f,
        0.99f};
    for (const auto pixelLocalX : localCoordinates) {
        for (const auto sunLocalX : localCoordinates) {
            if (!validatePackedEyeRay(
                    pixelLocalX * 0.5f,
                    0.5f,
                    sunLocalX,
                    0.5f,
                    false,
                    true) ||
                !validatePackedEyeRay(
                    0.5f + pixelLocalX * 0.5f,
                    0.5f,
                    sunLocalX,
                    0.5f,
                    true,
                    true)) {
                std::cerr << "Eye-local Sunbeams ray crossed the stereo seam\n";
                return 1;
            }
        }
    }
    constexpr std::array<float, 4> offscreenSources{
        -8.0f,
        -1.0f,
        2.0f,
        9.0f
    };
    for (const auto source : offscreenSources) {
        if (!validatePackedEyeRay(
                0.25f,
                0.5f,
                source,
                0.5f,
                false,
                false) ||
            !validatePackedEyeRay(
                0.75f,
                0.5f,
                source,
                0.5f,
                true,
                false)) {
            std::cerr <<
                "Off-screen Sunbeams ray did not clip to its eye boundary\n";
            return 1;
        }
    }
    if (!validatePackedEyeRay(
            0.25f,
            0.5f,
            0.5f,
            -8.0f,
            false,
            false) ||
        !validatePackedEyeRay(
            0.75f,
            0.5f,
            0.5f,
            9.0f,
            true,
            false)) {
        std::cerr <<
            "Vertical off-screen Sunbeams ray did not clip to the viewport\n";
        return 1;
    }

    constexpr std::array<std::array<float, 2>, 4> rearDirections{
        std::array<float, 2>{ 1.0f, 0.0f },
        std::array<float, 2>{ -1.0f, 0.0f },
        std::array<float, 2>{ 0.6f, 0.8f },
        std::array<float, 2>{ -0.6f, -0.8f }
    };
    for (const auto& direction : rearDirections) {
        std::array<float, 2> firstRay{};
        std::array<float, 2> secondRay{};
        std::array<float, 2> rightEyeRay{};
        const auto sunParamsX = 16.0f + direction[0];
        if (!validateDirectionalPackedEyeRay(
                0.1f,
                0.25f,
                sunParamsX,
                direction[1],
                false,
                firstRay) ||
            !validateDirectionalPackedEyeRay(
                0.4f,
                0.75f,
                sunParamsX,
                direction[1],
                false,
                secondRay) ||
            !validateDirectionalPackedEyeRay(
                0.75f,
                0.5f,
                sunParamsX,
                direction[1],
                true,
                rightEyeRay) ||
            std::abs(firstRay[0] - secondRay[0]) > 0.00001f ||
            std::abs(firstRay[1] - secondRay[1]) > 0.00001f ||
            std::abs(firstRay[0] - rightEyeRay[0]) > 0.00001f ||
            std::abs(firstRay[1] - rightEyeRay[1]) > 0.00001f) {
            std::cerr <<
                "Rear Sunbeams rays converged or diverged by pixel/eye\n";
            return 1;
        }
    }
    return 0;
}
