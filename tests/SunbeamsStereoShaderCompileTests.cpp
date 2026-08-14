#include "render/SunbeamsStereoShaders.h"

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
        const float sunLocalX,
        const bool rightEye,
        const bool sourceMustRemainInsideEye)
    {
        constexpr float epsilon = 0.00001f;
        constexpr unsigned sampleCount = 128;
        const float eyeBase = rightEye ? 0.5f : 0.0f;
        const float eyeLimit = eyeBase + 0.5f;
        const float eyeLocalX = (packedPixelX - eyeBase) * 2.0f;
        const float step = (sunLocalX - eyeLocalX) *
            0.5f / static_cast<float>(sampleCount);
        float sampleX = packedPixelX;
        for (unsigned index = 0; index < sampleCount; ++index) {
            const auto maskX = (std::clamp)(
                sampleX,
                eyeBase + epsilon,
                eyeLimit - epsilon);
            if (maskX < eyeBase || maskX > eyeLimit ||
                (sourceMustRemainInsideEye &&
                    (sampleX < eyeBase - epsilon ||
                        sampleX > eyeLimit + epsilon))) {
                return false;
            }
            sampleX += step;
        }
        const float expectedSource = eyeBase + sunLocalX * 0.5f;
        return std::abs(sampleX - expectedSource) <= epsilon;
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
    auto* cameraParams = constants->GetVariableByName("CameraParams");
    auto* sunParams = constants->GetVariableByName("SunParams");
    D3D11_SHADER_VARIABLE_DESC cameraParamsDescription{};
    D3D11_SHADER_VARIABLE_DESC sunParamsDescription{};
    if (!cameraParams || !sunParams ||
        FAILED(cameraParams->GetDesc(&cameraParamsDescription)) ||
        FAILED(sunParams->GetDesc(&sunParamsDescription)) ||
        cameraParamsDescription.StartOffset != 2 * sizeof(float) * 4 ||
        cameraParamsDescription.Size != sizeof(float) * 4 ||
        sunParamsDescription.StartOffset != 3 * sizeof(float) * 4 ||
        sunParamsDescription.Size != sizeof(float) * 4) {
        std::cerr <<
            "Sunbeams per-eye coordinate carrier ABI changed\n";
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
            1)) {
        std::cerr << "Sunbeams shader resource ABI changed\n";
        return 1;
    }

    constexpr std::array<float, 5> localCoordinates{
        0.0f,
        0.17f,
        0.5f,
        0.83f,
        1.0f};
    for (const auto pixelLocalX : localCoordinates) {
        for (const auto sunLocalX : localCoordinates) {
            if (!validatePackedEyeRay(
                    pixelLocalX * 0.5f,
                    sunLocalX,
                    false,
                    true) ||
                !validatePackedEyeRay(
                    0.5f + pixelLocalX * 0.5f,
                    sunLocalX,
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
        if (!validatePackedEyeRay(0.25f, source, false, false) ||
            !validatePackedEyeRay(0.75f, source, true, false)) {
            std::cerr <<
                "Off-screen Sunbeams mask lookup crossed the stereo seam\n";
            return 1;
        }
    }
    if (!validatePackedEyeRay(0.25f, -2.0f, false, false) ||
        !validatePackedEyeRay(0.75f, 3.0f, true, false)) {
        std::cerr <<
            "Distinct per-eye Sunbeams sources were not preserved\n";
        return 1;
    }
    return 0;
}
