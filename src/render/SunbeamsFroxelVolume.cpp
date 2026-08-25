#include "PCH.h"

#include "render/SunbeamsFroxelVolume.h"

#include "render/SunbeamsFroxelShaders.h"
#include "support/Logger.h"

#include <array>
#include <cstring>

namespace godrays::render
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        [[nodiscard]] HRESULT compileShader(
            const char* source,
            const char* sourceName,
            const char* target,
            ComPtr<ID3DBlob>& bytecode) noexcept
        {
            ComPtr<ID3DBlob> errors;
            const auto result = D3DCompile(
                source,
                std::strlen(source),
                sourceName,
                nullptr,
                nullptr,
                "main",
                target,
                D3DCOMPILE_ENABLE_STRICTNESS |
                    D3DCOMPILE_WARNINGS_ARE_ERRORS |
                    D3DCOMPILE_OPTIMIZATION_LEVEL3,
                0,
                bytecode.ReleaseAndGetAddressOf(),
                errors.GetAddressOf());
            if (FAILED(result)) {
                logging::critical(
                    "Owned froxel shader compilation failed [{}]: result=0x{:08X}, detail={}",
                    sourceName,
                    static_cast<std::uint32_t>(result),
                    errors ?
                        static_cast<const char*>(
                            errors->GetBufferPointer()) :
                        "no compiler diagnostics");
            }
            return result;
        }

        [[nodiscard]] constexpr std::uint32_t dispatchCount(
            std::uint32_t extent,
            std::uint32_t groupSize) noexcept
        {
            return (extent + groupSize - 1u) / groupSize;
        }

        [[nodiscard]] bool supportsTypedVolumeFormat(
            ID3D11Device* device,
            DXGI_FORMAT format) noexcept
        {
            if (!device) {
                return false;
            }
            UINT formatSupport{};
            if (FAILED(device->CheckFormatSupport(format, &formatSupport))) {
                return false;
            }
            constexpr UINT requiredFormatSupport =
                D3D11_FORMAT_SUPPORT_TEXTURE3D |
                D3D11_FORMAT_SUPPORT_SHADER_SAMPLE |
                D3D11_FORMAT_SUPPORT_TYPED_UNORDERED_ACCESS_VIEW;
            if ((formatSupport & requiredFormatSupport) !=
                requiredFormatSupport) {
                return false;
            }

            D3D11_FEATURE_DATA_FORMAT_SUPPORT2 extendedSupport{
                .InFormat = format
            };
            const auto extendedResult = device->CheckFeatureSupport(
                D3D11_FEATURE_FORMAT_SUPPORT2,
                &extendedSupport,
                sizeof(extendedSupport));
            constexpr UINT requiredExtendedSupport =
                D3D11_FORMAT_SUPPORT2_UAV_TYPED_LOAD |
                D3D11_FORMAT_SUPPORT2_UAV_TYPED_STORE;
            if (SUCCEEDED(extendedResult)) {
                return (extendedSupport.OutFormatSupport2 &
                           requiredExtendedSupport) ==
                    requiredExtendedSupport;
            }
            return format == DXGI_FORMAT_R32_FLOAT;
        }
    }

    bool SunbeamsFroxelVolume::prepareShaders() noexcept
    {
        if (preparationAttempted_) {
            return shadersReady_;
        }
        preparationAttempted_ = true;
        auto result = compileShader(
            sunbeams_froxel_shaders::generate,
            "FO4VRGodraysFroxelGenerateCS",
            "cs_5_0",
            generateBytecode_);
        if (SUCCEEDED(result)) {
            result = compileShader(
                sunbeams_froxel_shaders::integrate,
                "FO4VRGodraysFroxelIntegrateCS",
                "cs_5_0",
                integrateBytecode_);
        }
        if (SUCCEEDED(result)) {
            result = compileShader(
                sunbeams_froxel_shaders::apply,
                "FO4VRGodraysFroxelApplyPS",
                "ps_5_0",
                applyBytecode_);
        }
        lastResult_ = result;
        shadersReady_ = SUCCEEDED(result) &&
            generateBytecode_ && integrateBytecode_ && applyBytecode_;
        return shadersReady_;
    }

    bool SunbeamsFroxelVolume::initializeDevice(
        ID3D11Device* device) noexcept
    {
        if (device_ && device_.Get() != device) {
            lastResult_ = E_NOINTERFACE;
            return false;
        }
        if (device_ && generateShader_ && integrateShader_ && applyShader_) {
            return true;
        }
        if (!device || !shadersReady_) {
            lastResult_ = E_POINTER;
            return false;
        }
        auto result = device->CreateComputeShader(
            generateBytecode_->GetBufferPointer(),
            generateBytecode_->GetBufferSize(),
            nullptr,
            generateShader_.ReleaseAndGetAddressOf());
        if (SUCCEEDED(result)) {
            result = device->CreateComputeShader(
                integrateBytecode_->GetBufferPointer(),
                integrateBytecode_->GetBufferSize(),
                nullptr,
                integrateShader_.ReleaseAndGetAddressOf());
        }
        if (SUCCEEDED(result)) {
            result = device->CreatePixelShader(
                applyBytecode_->GetBufferPointer(),
                applyBytecode_->GetBufferSize(),
                nullptr,
                applyShader_.ReleaseAndGetAddressOf());
        }
        lastResult_ = result;
        if (FAILED(result) || !generateShader_ || !integrateShader_ ||
            !applyShader_) {
            return false;
        }
        device_ = device;
        return true;
    }

    bool SunbeamsFroxelVolume::initializeResources() noexcept
    {
        if (resourcesReady_) {
            return true;
        }
        if (!device_) {
            lastResult_ = E_POINTER;
            return false;
        }

        volumeFormat_ = supportsTypedVolumeFormat(
                            device_.Get(),
                            DXGI_FORMAT_R16_FLOAT) ?
            DXGI_FORMAT_R16_FLOAT :
            DXGI_FORMAT_R32_FLOAT;
        if (!supportsTypedVolumeFormat(device_.Get(), volumeFormat_)) {
            lastResult_ = E_NOTIMPL;
            return false;
        }

        D3D11_TEXTURE3D_DESC textureDescription{};
        textureDescription.Width = width;
        textureDescription.Height = height;
        textureDescription.Depth = depth;
        textureDescription.MipLevels = 1;
        textureDescription.Format = volumeFormat_;
        textureDescription.Usage = D3D11_USAGE_DEFAULT;
        textureDescription.BindFlags =
            D3D11_BIND_SHADER_RESOURCE |
            D3D11_BIND_UNORDERED_ACCESS;
        auto result = device_->CreateTexture3D(
            &textureDescription,
            nullptr,
            volumeTexture_.ReleaseAndGetAddressOf());

        D3D11_SHADER_RESOURCE_VIEW_DESC sourceDescription{};
        sourceDescription.Format = volumeFormat_;
        sourceDescription.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE3D;
        sourceDescription.Texture3D.MostDetailedMip = 0;
        sourceDescription.Texture3D.MipLevels = 1;
        if (SUCCEEDED(result)) {
            result = device_->CreateShaderResourceView(
                volumeTexture_.Get(),
                &sourceDescription,
                volumeSource_.ReleaseAndGetAddressOf());
        }

        D3D11_UNORDERED_ACCESS_VIEW_DESC targetDescription{};
        targetDescription.Format = volumeFormat_;
        targetDescription.ViewDimension = D3D11_UAV_DIMENSION_TEXTURE3D;
        targetDescription.Texture3D.MipSlice = 0;
        targetDescription.Texture3D.FirstWSlice = 0;
        targetDescription.Texture3D.WSize = depth;
        if (SUCCEEDED(result)) {
            result = device_->CreateUnorderedAccessView(
                volumeTexture_.Get(),
                &targetDescription,
                volumeTarget_.ReleaseAndGetAddressOf());
        }
        lastResult_ = result;
        resourcesReady_ = SUCCEEDED(result) && volumeTexture_ &&
            volumeSource_ && volumeTarget_;
        if (!resourcesReady_) {
            releaseSizeDependentResources();
        }
        return resourcesReady_;
    }

    void SunbeamsFroxelVolume::releaseSizeDependentResources() noexcept
    {
        volumeTexture_.Reset();
        volumeSource_.Reset();
        volumeTarget_.Reset();
        volumeFormat_ = DXGI_FORMAT_UNKNOWN;
        resourcesReady_ = false;
    }

    bool SunbeamsFroxelVolume::dispatch(
        ID3D11DeviceContext* context,
        ID3D11ShaderResourceView* directionalShadow,
        ID3D11SamplerState* comparisonSampler,
        ID3D11Buffer* worldVolumeConstants,
        ID3D11Buffer* nativeDFLightConstants,
        ID3D11Buffer* nativeStereoConstants,
        ID3D11Buffer* nativeCameraConstants,
        ID3D11Buffer* samplingConstants) noexcept
    {
        if (!context ||
            context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE ||
            !resourcesReady_ || !generateShader_ || !integrateShader_ ||
            !directionalShadow || !comparisonSampler ||
            !worldVolumeConstants || !nativeDFLightConstants ||
            !nativeStereoConstants || !nativeCameraConstants ||
            !samplingConstants) {
            lastResult_ = E_POINTER;
            return false;
        }

        context->CSSetShader(generateShader_.Get(), nullptr, 0);
        context->CSSetShaderResources(0, 1, &directionalShadow);
        context->CSSetSamplers(0, 1, &comparisonSampler);
        std::array<ID3D11Buffer*, 5> constantBuffers{
            worldVolumeConstants,
            nativeDFLightConstants,
            nativeStereoConstants,
            nativeCameraConstants,
            samplingConstants
        };
        context->CSSetConstantBuffers(
            0,
            static_cast<UINT>(constantBuffers.size()),
            constantBuffers.data());
        auto* volumeTarget = volumeTarget_.Get();
        context->CSSetUnorderedAccessViews(
            0,
            1,
            &volumeTarget,
            nullptr);
        context->Dispatch(
            dispatchCount(width, 8u),
            dispatchCount(height, 8u),
            dispatchCount(depth, 4u));

        ID3D11ShaderResourceView* nullSource{};
        ID3D11UnorderedAccessView* nullTarget{};
        context->CSSetShaderResources(0, 1, &nullSource);
        context->CSSetUnorderedAccessViews(0, 1, &nullTarget, nullptr);

        context->CSSetShader(integrateShader_.Get(), nullptr, 0);
        volumeTarget = volumeTarget_.Get();
        context->CSSetUnorderedAccessViews(
            0,
            1,
            &volumeTarget,
            nullptr);
        context->Dispatch(
            dispatchCount(width, 8u),
            dispatchCount(height, 8u),
            1);
        context->CSSetUnorderedAccessViews(0, 1, &nullTarget, nullptr);
        context->CSSetShader(nullptr, nullptr, 0);

        lastResult_ = S_OK;
        ++dispatches_;
        return true;
    }

    ID3D11PixelShader* SunbeamsFroxelVolume::applyShader() const noexcept
    {
        return applyShader_.Get();
    }

    ID3D11ShaderResourceView*
        SunbeamsFroxelVolume::integratedVolumeSource() const noexcept
    {
        return volumeSource_.Get();
    }

    SunbeamsFroxelVolumeSnapshot
        SunbeamsFroxelVolume::snapshot() const noexcept
    {
        return {
            .preparationAttempted = preparationAttempted_,
            .shadersReady = shadersReady_,
            .deviceReady = device_ && generateShader_ && integrateShader_ &&
                applyShader_,
            .resourcesReady = resourcesReady_,
            .lastResult = lastResult_,
            .dispatches = dispatches_,
            .width = width,
            .height = height,
            .depth = depth,
            .format = static_cast<std::uint32_t>(volumeFormat_)
        };
    }
}
