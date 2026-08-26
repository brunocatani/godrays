#include "PCH.h"

#include "render/SunbeamsOwnedRenderer.h"

#include "render/D3D11Bootstrap.h"
#include "render/D3D11StateGuard.h"
#include "render/ShadowResourceDiagnostic.h"
#include "render/StereoCamera.h"
#include "render/SunbeamsFroxelVolume.h"
#include "render/SunbeamsOwnedShaders.h"
#include "support/Logger.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

#include <d3dcompiler.h>
#include <wrl/client.h>

namespace godrays::render
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr std::uint32_t imageSpaceConstantsSlot = 2;
        constexpr std::uint32_t sceneDepthSlot = 2;
        constexpr std::uint32_t directionalShadowSlot = 3;
        constexpr std::uint32_t comparisonSamplerSlot = 2;
        constexpr float temporalHistoryWeight = 0.9F;
        constexpr float temporalDepthRejectStart = 0.001F;
        constexpr float temporalDepthRejectEnd = 0.01F;
        constexpr float temporalTeleportDistance = 256.0F;
        constexpr float detailedShaftWeight = 0.875F;

        struct alignas(16) TemporalConstants final
        {
            float currentEyeOrigin[2][4]{};
            float previousEyeOrigin[2][4]{};
            float previousViewProjection[2][16]{};
            float parameters[4]{};
        };

        static_assert(sizeof(TemporalConstants) == 208);
        static_assert(sizeof(TemporalConstants) % 16 == 0);

        struct alignas(16) SamplingConstants final
        {
            float parameters[4]{};
            float eyeOrigins[2][4]{};
            float densityParameters[4]{};
            float applyParameters[4]{};
        };

        static_assert(sizeof(SamplingConstants) == 80);
        static_assert(sizeof(SamplingConstants) % 16 == 0);

        struct Runtime final
        {
            std::mutex mutex;
            ComPtr<ID3DBlob> vertexBytecode;
            ComPtr<ID3DBlob> hybridRaymarchBytecode;
            ComPtr<ID3DBlob> blurHorizontalBytecode;
            ComPtr<ID3DBlob> blurVerticalBytecode;
            ComPtr<ID3DBlob> temporalBytecode;
            ComPtr<ID3DBlob> compositeBytecode;
            ComPtr<ID3D11Device> device;
            ComPtr<ID3D11VertexShader> vertexShader;
            ComPtr<ID3D11PixelShader> hybridRaymarchShader;
            ComPtr<ID3D11PixelShader> blurHorizontalShader;
            ComPtr<ID3D11PixelShader> blurVerticalShader;
            ComPtr<ID3D11PixelShader> temporalShader;
            ComPtr<ID3D11PixelShader> compositeShader;
            ComPtr<ID3D11Texture2D> glareTextureA;
            ComPtr<ID3D11ShaderResourceView> glareSourceA;
            ComPtr<ID3D11RenderTargetView> glareTargetA;
            ComPtr<ID3D11Texture2D> glareTextureB;
            ComPtr<ID3D11ShaderResourceView> glareSourceB;
            ComPtr<ID3D11RenderTargetView> glareTargetB;
            ComPtr<ID3D11Texture2D> receiverDepthTexture;
            ComPtr<ID3D11ShaderResourceView> receiverDepthSource;
            ComPtr<ID3D11RenderTargetView> receiverDepthTarget;
            std::array<ComPtr<ID3D11Texture2D>, 2>
                historyGlareTextures;
            std::array<ComPtr<ID3D11ShaderResourceView>, 2>
                historyGlareSources;
            std::array<ComPtr<ID3D11RenderTargetView>, 2>
                historyGlareTargets;
            std::array<ComPtr<ID3D11Texture2D>, 2> historyDepthTextures;
            std::array<ComPtr<ID3D11ShaderResourceView>, 2>
                historyDepthSources;
            std::array<ComPtr<ID3D11RenderTargetView>, 2>
                historyDepthTargets;
            ComPtr<ID3D11Buffer> temporalConstants;
            ComPtr<ID3D11Buffer> samplingConstants;
            ComPtr<ID3D11SamplerState> historySampler;
            ComPtr<ID3D11DepthStencilState> depthState;
            ComPtr<ID3D11RasterizerState> rasterState;
            SunbeamsFroxelVolume froxelVolume;
            bool preparationAttempted{};
            bool shadersReady{};
            bool resourcesReady{};
            bool temporalHistoryValid{};
            std::uint32_t historyWriteIndex{};
            std::uint64_t temporalFrames{};
            std::uint64_t temporalResets{};
            std::uint64_t samplingFrames{};
            StereoCameraSnapshot previousCamera;
            std::int32_t lastResult{ E_PENDING };
            std::uint32_t fullWidth{};
            std::uint32_t fullHeight{};
            std::uint32_t halfWidth{};
            std::uint32_t halfHeight{};
        };

        Runtime& runtime() noexcept
        {
            static Runtime value;
            return value;
        }

        std::atomic_uint64_t attempts{};
        std::atomic_uint64_t draws{};
        std::atomic_uint64_t failures{};
        std::atomic_bool rendererEnabled{ true };
        std::atomic_bool firstDrawReported{};
        std::atomic_bool firstHistoryBlendReported{};

        [[nodiscard]] HRESULT compileShader(
            const char* source,
            const char* sourceName,
            const char* target,
            const D3D_SHADER_MACRO* macros,
            ComPtr<ID3DBlob>& bytecode) noexcept
        {
            ComPtr<ID3DBlob> errors;
            const auto result = D3DCompile(
                source,
                std::strlen(source),
                sourceName,
                macros,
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
                    "Owned Godrays shader compilation failed [{}]: result=0x{:08X}, detail={}",
                    sourceName,
                    static_cast<std::uint32_t>(result),
                    errors ?
                        static_cast<const char*>(
                            errors->GetBufferPointer()) :
                        "no compiler diagnostics");
            }
            return result;
        }

        void releaseSizeDependentResources(Runtime& state) noexcept
        {
            if (state.temporalHistoryValid) {
                ++state.temporalResets;
            }
            state.glareTextureA.Reset();
            state.glareSourceA.Reset();
            state.glareTargetA.Reset();
            state.glareTextureB.Reset();
            state.glareSourceB.Reset();
            state.glareTargetB.Reset();
            state.receiverDepthTexture.Reset();
            state.receiverDepthSource.Reset();
            state.receiverDepthTarget.Reset();
            state.froxelVolume.releaseSizeDependentResources();
            for (auto& texture : state.historyGlareTextures) {
                texture.Reset();
            }
            for (auto& source : state.historyGlareSources) {
                source.Reset();
            }
            for (auto& target : state.historyGlareTargets) {
                target.Reset();
            }
            for (auto& texture : state.historyDepthTextures) {
                texture.Reset();
            }
            for (auto& source : state.historyDepthSources) {
                source.Reset();
            }
            for (auto& target : state.historyDepthTargets) {
                target.Reset();
            }
            state.temporalHistoryValid = false;
            state.historyWriteIndex = 0;
            state.previousCamera = {};
            state.resourcesReady = false;
            state.fullWidth = 0;
            state.fullHeight = 0;
            state.halfWidth = 0;
            state.halfHeight = 0;
        }

        [[nodiscard]] HRESULT createRenderTarget(
            ID3D11Device* device,
            std::uint32_t width,
            std::uint32_t height,
            DXGI_FORMAT format,
            ComPtr<ID3D11Texture2D>& texture,
            ComPtr<ID3D11ShaderResourceView>& source,
            ComPtr<ID3D11RenderTargetView>& target) noexcept
        {
            D3D11_TEXTURE2D_DESC description{};
            description.Width = width;
            description.Height = height;
            description.MipLevels = 1;
            description.ArraySize = 1;
            description.Format = format;
            description.SampleDesc = { 1, 0 };
            description.Usage = D3D11_USAGE_DEFAULT;
            description.BindFlags =
                D3D11_BIND_SHADER_RESOURCE |
                D3D11_BIND_RENDER_TARGET;
            auto result = device->CreateTexture2D(
                &description,
                nullptr,
                texture.ReleaseAndGetAddressOf());
            if (SUCCEEDED(result)) {
                result = device->CreateShaderResourceView(
                    texture.Get(),
                    nullptr,
                    source.ReleaseAndGetAddressOf());
            }
            if (SUCCEEDED(result)) {
                result = device->CreateRenderTargetView(
                    texture.Get(),
                    nullptr,
                    target.ReleaseAndGetAddressOf());
            }
            return result;
        }

        [[nodiscard]] bool initializeDeviceResources(
            Runtime& state,
            ID3D11Device* device) noexcept
        {
            if (state.device && state.device.Get() != device) {
                state.lastResult = E_NOINTERFACE;
                return false;
            }
            if (state.vertexShader && state.hybridRaymarchShader &&
                state.blurHorizontalShader && state.blurVerticalShader &&
                state.temporalShader && state.compositeShader &&
                state.temporalConstants && state.samplingConstants &&
                state.historySampler &&
                state.depthState && state.rasterState &&
                state.froxelVolume.snapshot().deviceReady) {
                return true;
            }
            if (!device || !state.shadersReady) {
                state.lastResult = E_POINTER;
                return false;
            }

            auto result = device->CreateVertexShader(
                state.vertexBytecode->GetBufferPointer(),
                state.vertexBytecode->GetBufferSize(),
                nullptr,
                state.vertexShader.ReleaseAndGetAddressOf());
            if (SUCCEEDED(result)) {
                result = device->CreatePixelShader(
                    state.hybridRaymarchBytecode->GetBufferPointer(),
                    state.hybridRaymarchBytecode->GetBufferSize(),
                    nullptr,
                    state.hybridRaymarchShader.ReleaseAndGetAddressOf());
            }
            if (SUCCEEDED(result)) {
                result = device->CreatePixelShader(
                    state.blurHorizontalBytecode->GetBufferPointer(),
                    state.blurHorizontalBytecode->GetBufferSize(),
                    nullptr,
                    state.blurHorizontalShader.ReleaseAndGetAddressOf());
            }
            if (SUCCEEDED(result)) {
                result = device->CreatePixelShader(
                    state.blurVerticalBytecode->GetBufferPointer(),
                    state.blurVerticalBytecode->GetBufferSize(),
                    nullptr,
                    state.blurVerticalShader.ReleaseAndGetAddressOf());
            }
            if (SUCCEEDED(result)) {
                result = device->CreatePixelShader(
                    state.temporalBytecode->GetBufferPointer(),
                    state.temporalBytecode->GetBufferSize(),
                    nullptr,
                    state.temporalShader.ReleaseAndGetAddressOf());
            }
            if (SUCCEEDED(result)) {
                result = device->CreatePixelShader(
                    state.compositeBytecode->GetBufferPointer(),
                    state.compositeBytecode->GetBufferSize(),
                    nullptr,
                    state.compositeShader.ReleaseAndGetAddressOf());
            }

            D3D11_SAMPLER_DESC historySampler{};
            historySampler.Filter = D3D11_FILTER_MIN_MAG_LINEAR_MIP_POINT;
            historySampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            historySampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            historySampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            historySampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
            historySampler.MinLOD = 0.0F;
            historySampler.MaxLOD = D3D11_FLOAT32_MAX;
            if (SUCCEEDED(result)) {
                result = device->CreateSamplerState(
                    &historySampler,
                    state.historySampler.ReleaseAndGetAddressOf());
            }

            D3D11_BUFFER_DESC temporalConstants{};
            temporalConstants.ByteWidth =
                static_cast<UINT>(sizeof(TemporalConstants));
            temporalConstants.Usage = D3D11_USAGE_DYNAMIC;
            temporalConstants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            temporalConstants.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (SUCCEEDED(result)) {
                result = device->CreateBuffer(
                    &temporalConstants,
                    nullptr,
                    state.temporalConstants.ReleaseAndGetAddressOf());
            }

            D3D11_BUFFER_DESC samplingConstants = temporalConstants;
            samplingConstants.ByteWidth =
                static_cast<UINT>(sizeof(SamplingConstants));
            if (SUCCEEDED(result)) {
                result = device->CreateBuffer(
                    &samplingConstants,
                    nullptr,
                    state.samplingConstants.ReleaseAndGetAddressOf());
            }

            D3D11_DEPTH_STENCIL_DESC depth{};
            depth.DepthEnable = FALSE;
            depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
            if (SUCCEEDED(result)) {
                result = device->CreateDepthStencilState(
                    &depth,
                    state.depthState.ReleaseAndGetAddressOf());
            }

            D3D11_RASTERIZER_DESC raster{};
            raster.FillMode = D3D11_FILL_SOLID;
            raster.CullMode = D3D11_CULL_NONE;
            raster.DepthClipEnable = TRUE;
            if (SUCCEEDED(result)) {
                result = device->CreateRasterizerState(
                    &raster,
                    state.rasterState.ReleaseAndGetAddressOf());
            }
            if (SUCCEEDED(result) &&
                !state.froxelVolume.initializeDevice(device)) {
                result = static_cast<HRESULT>(
                    state.froxelVolume.snapshot().lastResult);
            }

            state.lastResult = result;
            if (FAILED(result) || !state.vertexShader ||
                !state.hybridRaymarchShader ||
                !state.blurHorizontalShader ||
                !state.blurVerticalShader || !state.temporalShader ||
                !state.compositeShader || !state.temporalConstants ||
                !state.samplingConstants || !state.historySampler ||
                !state.depthState || !state.rasterState) {
                return false;
            }
            state.device = device;
            return true;
        }

        [[nodiscard]] bool initializeSizeDependentResources(
            Runtime& state,
            std::uint32_t fullWidth,
            std::uint32_t fullHeight) noexcept
        {
            const auto halfWidth = (fullWidth + 1u) / 2u;
            const auto halfHeight = (fullHeight + 1u) / 2u;
            if (state.resourcesReady && state.fullWidth == fullWidth &&
                state.fullHeight == fullHeight &&
                state.halfWidth == halfWidth &&
                state.halfHeight == halfHeight) {
                return true;
            }
            releaseSizeDependentResources(state);
            if (!state.device || fullWidth == 0 || fullHeight == 0 ||
                fullWidth % 2u != 0 || halfWidth % 2u != 0) {
                state.lastResult = E_INVALIDARG;
                return false;
            }

            auto result = createRenderTarget(
                state.device.Get(),
                halfWidth,
                halfHeight,
                DXGI_FORMAT_R16_FLOAT,
                state.glareTextureA,
                state.glareSourceA,
                state.glareTargetA);
            if (SUCCEEDED(result)) {
                result = createRenderTarget(
                    state.device.Get(),
                    halfWidth,
                    halfHeight,
                    DXGI_FORMAT_R16_FLOAT,
                    state.glareTextureB,
                    state.glareSourceB,
                    state.glareTargetB);
            }
            if (SUCCEEDED(result)) {
                result = createRenderTarget(
                    state.device.Get(),
                    halfWidth,
                    halfHeight,
                    DXGI_FORMAT_R32_FLOAT,
                    state.receiverDepthTexture,
                    state.receiverDepthSource,
                    state.receiverDepthTarget);
            }
            for (std::size_t index = 0;
                 index < state.historyGlareTextures.size() &&
                 SUCCEEDED(result);
                 ++index) {
                result = createRenderTarget(
                    state.device.Get(),
                    halfWidth,
                    halfHeight,
                    DXGI_FORMAT_R16_FLOAT,
                    state.historyGlareTextures[index],
                    state.historyGlareSources[index],
                    state.historyGlareTargets[index]);
                if (SUCCEEDED(result)) {
                    result = createRenderTarget(
                        state.device.Get(),
                        halfWidth,
                        halfHeight,
                        DXGI_FORMAT_R32_FLOAT,
                        state.historyDepthTextures[index],
                        state.historyDepthSources[index],
                        state.historyDepthTargets[index]);
                }
            }
            if (SUCCEEDED(result) &&
                !state.froxelVolume.initializeResources()) {
                result = static_cast<HRESULT>(
                    state.froxelVolume.snapshot().lastResult);
            }
            state.lastResult = result;
            state.resourcesReady = SUCCEEDED(result) &&
                state.glareSourceA && state.glareTargetA &&
                state.glareSourceB && state.glareTargetB &&
                state.receiverDepthSource && state.receiverDepthTarget &&
                state.historyGlareSources[0] &&
                state.historyGlareTargets[0] &&
                state.historyGlareSources[1] &&
                state.historyGlareTargets[1] &&
                state.historyDepthSources[0] &&
                state.historyDepthTargets[0] &&
                state.historyDepthSources[1] &&
                state.historyDepthTargets[1] &&
                state.froxelVolume.snapshot().resourcesReady;
            if (!state.resourcesReady) {
                releaseSizeDependentResources(state);
                return false;
            }
            state.fullWidth = fullWidth;
            state.fullHeight = fullHeight;
            state.halfWidth = halfWidth;
            state.halfHeight = halfHeight;
            return true;
        }

        [[nodiscard]] bool inspectRenderTarget(
            ID3D11RenderTargetView* target,
            ComPtr<ID3D11Texture2D>& texture,
            D3D11_TEXTURE2D_DESC& description) noexcept
        {
            if (!target) {
                return false;
            }
            ComPtr<ID3D11Resource> resource;
            target->GetResource(&resource);
            if (!resource || FAILED(resource.As(&texture)) || !texture) {
                return false;
            }
            texture->GetDesc(&description);
            return description.Width > 0 && description.Height > 0 &&
                description.MipLevels == 1 &&
                description.ArraySize == 1 &&
                description.Format == DXGI_FORMAT_R11G11B10_FLOAT &&
                description.SampleDesc.Count == 1;
        }

        [[nodiscard]] bool inspectSceneColor(
            ID3D11ShaderResourceView* source,
            ID3D11Texture2D* outputTexture,
            const D3D11_TEXTURE2D_DESC& outputDescription) noexcept
        {
            if (!source || !outputTexture) {
                return false;
            }
            ComPtr<ID3D11Resource> resource;
            ComPtr<ID3D11Texture2D> texture;
            source->GetResource(resource.GetAddressOf());
            if (!resource || FAILED(resource.As(&texture)) || !texture ||
                texture.Get() == outputTexture) {
                return false;
            }
            D3D11_TEXTURE2D_DESC description{};
            texture->GetDesc(&description);
            return description.Width == outputDescription.Width &&
                description.Height == outputDescription.Height &&
                description.MipLevels == 1 &&
                description.ArraySize == 1 &&
                description.Format == DXGI_FORMAT_R11G11B10_FLOAT &&
                description.SampleDesc.Count == 1;
        }

        void bindFullscreenState(
            Runtime& state,
            ID3D11DeviceContext* context,
            float width,
            float height) noexcept
        {
            context->IASetInputLayout(nullptr);
            context->IASetPrimitiveTopology(
                D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            context->VSSetShader(state.vertexShader.Get(), nullptr, 0);
            context->GSSetShader(nullptr, nullptr, 0);
            context->HSSetShader(nullptr, nullptr, 0);
            context->DSSetShader(nullptr, nullptr, 0);
            context->OMSetDepthStencilState(state.depthState.Get(), 0);
            context->RSSetState(state.rasterState.Get());
            const D3D11_VIEWPORT viewport{
                .TopLeftX = 0.0f,
                .TopLeftY = 0.0f,
                .Width = width,
                .Height = height,
                .MinDepth = 0.0f,
                .MaxDepth = 1.0f
            };
            context->RSSetViewports(1, &viewport);
            context->SetPredication(nullptr, FALSE);
        }

        [[nodiscard]] bool cameraHistoryIsContinuous(
            const StereoCameraSnapshot& current,
            const StereoCameraSnapshot& previous) noexcept
        {
            if (!current.valid || !previous.valid) {
                return false;
            }
            constexpr auto maximumDistanceSquared =
                temporalTeleportDistance * temporalTeleportDistance;
            for (std::size_t eye = 0; eye < 2; ++eye) {
                float distanceSquared{};
                for (std::size_t component = 0;
                     component < 3;
                     ++component) {
                    const auto difference =
                        current.origin[eye][component] -
                        previous.origin[eye][component];
                    if (!std::isfinite(difference)) {
                        return false;
                    }
                    distanceSquared += difference * difference;
                }
                if (!std::isfinite(distanceSquared) ||
                    distanceSquared > maximumDistanceSquared) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool uploadSamplingConstants(
            Runtime& state,
            ID3D11DeviceContext* context,
            const StereoCameraSnapshot& camera) noexcept
        {
            if (!context || !state.samplingConstants || !camera.valid) {
                state.lastResult = E_POINTER;
                return false;
            }
            constexpr std::array<float, 8> temporalPhases{
                0.0F,
                0.5F,
                0.25F,
                0.75F,
                0.125F,
                0.625F,
                0.375F,
                0.875F
            };
            SamplingConstants values{};
            const auto phaseIndex = state.samplingFrames & 7u;
            values.parameters[0] = temporalPhases[phaseIndex];
            values.parameters[1] = static_cast<float>(phaseIndex);
            values.parameters[2] = detailedShaftWeight;
            for (std::size_t eye = 0; eye < 2; ++eye) {
                std::copy(
                    camera.origin[eye].begin(),
                    camera.origin[eye].end(),
                    values.eyeOrigins[eye]);
            }
            values.densityParameters[0] = 0.0125F;
            values.densityParameters[1] = 0.5F;
            values.densityParameters[2] = 1.0F / 128.0F;
            values.densityParameters[3] = 1.8F;
            values.applyParameters[0] = 0.35F;
            values.applyParameters[1] = 0.75F;
            values.applyParameters[2] = 1.2F;
            values.applyParameters[3] = 0.01F;

            D3D11_MAPPED_SUBRESOURCE mapped{};
            const auto result = context->Map(
                state.samplingConstants.Get(),
                0,
                D3D11_MAP_WRITE_DISCARD,
                0,
                &mapped);
            state.lastResult = result;
            if (FAILED(result) || !mapped.pData) {
                return false;
            }
            std::memcpy(mapped.pData, &values, sizeof(values));
            context->Unmap(state.samplingConstants.Get(), 0);
            ++state.samplingFrames;
            return true;
        }

        [[nodiscard]] bool uploadTemporalConstants(
            Runtime& state,
            ID3D11DeviceContext* context,
            const StereoCameraSnapshot& current,
            bool historyUsable) noexcept
        {
            if (!context || !state.temporalConstants || !current.valid) {
                state.lastResult = E_POINTER;
                return false;
            }
            const auto& previous = historyUsable ?
                state.previousCamera : current;
            TemporalConstants values{};
            for (std::size_t eye = 0; eye < 2; ++eye) {
                std::copy(
                    current.origin[eye].begin(),
                    current.origin[eye].end(),
                    values.currentEyeOrigin[eye]);
                std::copy(
                    previous.origin[eye].begin(),
                    previous.origin[eye].end(),
                    values.previousEyeOrigin[eye]);
                std::copy(
                    previous.recordMatrixD0[eye].begin(),
                    previous.recordMatrixD0[eye].end(),
                    values.previousViewProjection[eye]);
            }
            values.parameters[0] = historyUsable ? 1.0F : 0.0F;
            values.parameters[1] = temporalHistoryWeight;
            values.parameters[2] = temporalDepthRejectStart;
            values.parameters[3] = temporalDepthRejectEnd;

            D3D11_MAPPED_SUBRESOURCE mapped{};
            const auto result = context->Map(
                state.temporalConstants.Get(),
                0,
                D3D11_MAP_WRITE_DISCARD,
                0,
                &mapped);
            state.lastResult = result;
            if (FAILED(result) || !mapped.pData) {
                return false;
            }
            std::memcpy(mapped.pData, &values, sizeof(values));
            context->Unmap(state.temporalConstants.Get(), 0);
            return true;
        }
    }

    bool prepareSunbeamsOwnedRenderer() noexcept
    {
        auto& state = runtime();
        std::scoped_lock lock(state.mutex);
        if (state.preparationAttempted) {
            return state.shadersReady;
        }
        state.preparationAttempted = true;

        auto result = compileShader(
            sunbeams_owned_shaders::vertex,
            "FO4VRGodraysOwnedVS",
            "vs_5_0",
            nullptr,
            state.vertexBytecode);
        if (SUCCEEDED(result)) {
            result = compileShader(
                sunbeams_owned_shaders::hybridRaymarch,
                "FO4VRGodraysOwnedHybridRaymarchPS",
                "ps_5_0",
                nullptr,
                state.hybridRaymarchBytecode);
        }
        constexpr D3D_SHADER_MACRO horizontalMacros[]{
            { "BLUR_HORIZONTAL", "1" },
            { nullptr, nullptr }
        };
        if (SUCCEEDED(result)) {
            result = compileShader(
                sunbeams_owned_shaders::blur,
                "FO4VRGodraysOwnedBlurHPS",
                "ps_5_0",
                horizontalMacros,
                state.blurHorizontalBytecode);
        }
        constexpr D3D_SHADER_MACRO verticalMacros[]{
            { "BLUR_VERTICAL", "1" },
            { nullptr, nullptr }
        };
        if (SUCCEEDED(result)) {
            result = compileShader(
                sunbeams_owned_shaders::blur,
                "FO4VRGodraysOwnedBlurVPS",
                "ps_5_0",
                verticalMacros,
                state.blurVerticalBytecode);
        }
        if (SUCCEEDED(result)) {
            result = compileShader(
                sunbeams_owned_shaders::temporal,
                "FO4VRGodraysOwnedTemporalPS",
                "ps_5_0",
                nullptr,
                state.temporalBytecode);
        }
        if (SUCCEEDED(result)) {
            result = compileShader(
                sunbeams_owned_shaders::composite,
                "FO4VRGodraysOwnedCompositePS",
                "ps_5_0",
                nullptr,
                state.compositeBytecode);
        }
        if (SUCCEEDED(result) && !state.froxelVolume.prepareShaders()) {
            result = static_cast<HRESULT>(
                state.froxelVolume.snapshot().lastResult);
        }
        state.lastResult = result;
        state.shadersReady = SUCCEEDED(result) &&
            state.vertexBytecode && state.hybridRaymarchBytecode &&
            state.blurHorizontalBytecode &&
            state.blurVerticalBytecode && state.temporalBytecode &&
            state.compositeBytecode &&
            state.froxelVolume.snapshot().shadersReady;
        if (state.shadersReady) {
            logging::info(
                "Prepared dual-band scalar VLS pipeline: world-stable density modulation, packed-stereo 640x192x96 prefix integration blended with a {}-weight half-resolution 64-sample detailed DFLight integration, stereo temporal rejection, bilateral volume filtering, positive local shaft-contrast extraction, and engine-owned fog preservation.",
                detailedShaftWeight);
        }
        return state.shadersReady;
    }

    void setSunbeamsOwnedRendererEnabled(const bool enabled) noexcept
    {
        const auto previous = rendererEnabled.exchange(
            enabled,
            std::memory_order_acq_rel);
        if (previous != enabled) {
            auto& state = runtime();
            std::scoped_lock lock(state.mutex);
            if (state.temporalHistoryValid) {
                ++state.temporalResets;
            }
            state.temporalHistoryValid = false;
            state.historyWriteIndex = 0;
            state.previousCamera = {};
            logging::info(
                "Custom Godrays renderer activation changed: enabled={}, temporalHistoryReset=true.",
                enabled);
        }
    }

    void renderSunbeamsOwnedRenderer(
        ID3D11DeviceContext* context) noexcept
    {
        if (!rendererEnabled.load(std::memory_order_acquire)) {
            return;
        }
        attempts.fetch_add(1, std::memory_order_relaxed);
        if (!context || context->GetType() !=
                D3D11_DEVICE_CONTEXT_IMMEDIATE) {
            failures.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        auto& state = runtime();
        std::unique_lock lock(state.mutex, std::try_to_lock);
        if (!lock.owns_lock() || !state.shadersReady) {
            failures.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        ComPtr<ID3D11RenderTargetView> outputTarget;
        ID3D11RenderTargetView* rawOutputTarget{};
        context->OMGetRenderTargets(1, &rawOutputTarget, nullptr);
        outputTarget.Attach(rawOutputTarget);
        ComPtr<ID3D11Texture2D> outputTexture;
        D3D11_TEXTURE2D_DESC outputDescription{};
        if (!inspectRenderTarget(
                outputTarget.Get(),
                outputTexture,
                outputDescription)) {
            state.lastResult = E_INVALIDARG;
            failures.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        ID3D11ShaderResourceView* rawSceneColor{};
        context->PSGetShaderResources(0, 1, &rawSceneColor);
        ComPtr<ID3D11ShaderResourceView> sceneColor;
        sceneColor.Attach(rawSceneColor);
        if (!inspectSceneColor(
                sceneColor.Get(),
                outputTexture.Get(),
                outputDescription)) {
            state.lastResult = E_INVALIDARG;
            failures.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        std::array<ID3D11ShaderResourceView*, 2> rawInputs{};
        context->PSGetShaderResources(
            sceneDepthSlot,
            static_cast<UINT>(rawInputs.size()),
            rawInputs.data());
        std::array<ComPtr<ID3D11ShaderResourceView>, 2> inputs;
        for (std::size_t index = 0; index < inputs.size(); ++index) {
            inputs[index].Attach(rawInputs[index]);
        }
        ID3D11SamplerState* rawComparisonSampler{};
        context->PSGetSamplers(
            comparisonSamplerSlot,
            1,
            &rawComparisonSampler);
        ComPtr<ID3D11SamplerState> comparisonSampler;
        comparisonSampler.Attach(rawComparisonSampler);
        std::array<ID3D11Buffer*, 5> rawConstants{};
        context->PSGetConstantBuffers(
            imageSpaceConstantsSlot,
            static_cast<UINT>(rawConstants.size()),
            rawConstants.data());
        std::array<ComPtr<ID3D11Buffer>, 5> constants;
        for (std::size_t index = 0; index < constants.size(); ++index) {
            constants[index].Attach(rawConstants[index]);
        }
        if (!inputs[0] || !inputs[1] || !comparisonSampler ||
            !constants[0] || !constants[1] || !constants[2] ||
            !constants[3] || !constants[4]) {
            state.lastResult = E_POINTER;
            failures.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        ComPtr<ID3D11Device> device;
        context->GetDevice(device.GetAddressOf());
        const auto bootstrap = d3d11BootstrapSnapshot();
        if (!device || !bootstrap.deviceCaptured ||
            bootstrap.device != reinterpret_cast<std::uintptr_t>(
                device.Get()) ||
            !initializeDeviceResources(state, device.Get()) ||
            !initializeSizeDependentResources(
                state,
                outputDescription.Width,
                outputDescription.Height)) {
            failures.fetch_add(1, std::memory_order_relaxed);
            return;
        }
        const auto currentCamera = captureStereoCameraSnapshot();
        if (!uploadSamplingConstants(state, context, currentCamera)) {
            failures.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        ScopedShadowResourceObservationSuppression suppression;
        D3D11StateGuard guard(context);
        if (!state.froxelVolume.dispatch(
                context,
                inputs[1].Get(),
                comparisonSampler.Get(),
                constants[1].Get(),
                constants[2].Get(),
                constants[3].Get(),
                constants[4].Get(),
                state.samplingConstants.Get())) {
            state.lastResult = static_cast<HRESULT>(
                state.froxelVolume.snapshot().lastResult);
            failures.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        bindFullscreenState(
            state,
            context,
            static_cast<float>(state.halfWidth),
            static_cast<float>(state.halfHeight));

        constexpr float blendFactor[4]{};
        context->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFFu);
        std::array<ID3D11RenderTargetView*, 2> hybridTargets{
            state.glareTargetA.Get(),
            state.receiverDepthTarget.Get()
        };
        context->OMSetRenderTargets(
            static_cast<UINT>(hybridTargets.size()),
            hybridTargets.data(),
            nullptr);
        context->PSSetShader(state.hybridRaymarchShader.Get(), nullptr, 0);
        std::array<ID3D11ShaderResourceView*, 3> hybridInputs{
            inputs[0].Get(),
            inputs[1].Get(),
            state.froxelVolume.integratedVolumeSource()
        };
        context->PSSetShaderResources(
            0,
            static_cast<UINT>(hybridInputs.size()),
            hybridInputs.data());
        std::array<ID3D11SamplerState*, 2> hybridSamplers{
            comparisonSampler.Get(),
            state.historySampler.Get()
        };
        context->PSSetSamplers(
            0,
            static_cast<UINT>(hybridSamplers.size()),
            hybridSamplers.data());
        std::array<ID3D11Buffer*, 5> hybridConstants{
            constants[1].Get(),
            constants[2].Get(),
            constants[3].Get(),
            constants[4].Get(),
            state.samplingConstants.Get()
        };
        context->PSSetConstantBuffers(
            0,
            static_cast<UINT>(hybridConstants.size()),
            hybridConstants.data());
        context->Draw(3, 0);

        ID3D11ShaderResourceView* resolvedGlareSource =
            state.glareSourceA.Get();
        const auto historyWasValid = state.temporalHistoryValid;
        const auto historyUsable = historyWasValid &&
            cameraHistoryIsContinuous(
                currentCamera,
                state.previousCamera);
        const auto temporalReady = currentCamera.valid &&
            uploadTemporalConstants(
                state,
                context,
                currentCamera,
                historyUsable);
        if (temporalReady) {
            const auto writeIndex = state.historyWriteIndex;
            const auto readIndex = writeIndex ^ 1u;
            std::array<ID3D11RenderTargetView*, 2> temporalTargets{
                state.historyGlareTargets[writeIndex].Get(),
                state.historyDepthTargets[writeIndex].Get()
            };
            context->OMSetRenderTargets(
                static_cast<UINT>(temporalTargets.size()),
                temporalTargets.data(),
                nullptr);
            context->PSSetShader(state.temporalShader.Get(), nullptr, 0);
            std::array<ID3D11ShaderResourceView*, 4> temporalInputs{
                state.glareSourceA.Get(),
                state.receiverDepthSource.Get(),
                state.historyGlareSources[readIndex].Get(),
                state.historyDepthSources[readIndex].Get()
            };
            context->PSSetShaderResources(
                0,
                static_cast<UINT>(temporalInputs.size()),
                temporalInputs.data());
            auto* rawHistorySampler = state.historySampler.Get();
            context->PSSetSamplers(0, 1, &rawHistorySampler);
            std::array<ID3D11Buffer*, 4> temporalConstantBuffers{
                state.temporalConstants.Get(),
                constants[2].Get(),
                constants[3].Get(),
                constants[4].Get()
            };
            context->PSSetConstantBuffers(
                0,
                static_cast<UINT>(temporalConstantBuffers.size()),
                temporalConstantBuffers.data());
            context->Draw(3, 0);

            resolvedGlareSource =
                state.historyGlareSources[writeIndex].Get();
            state.previousCamera = currentCamera;
            state.temporalHistoryValid = true;
            state.historyWriteIndex = readIndex;
            ++state.temporalFrames;
            if (historyWasValid && !historyUsable) {
                ++state.temporalResets;
            }
            if (historyUsable &&
                !firstHistoryBlendReported.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                logging::info(
                    "Applied first owned Godrays temporal history frame: stereoReprojection=true, historyWeight={}, depthReject=[{},{}], teleportResetDistance={}.",
                    temporalHistoryWeight,
                    temporalDepthRejectStart,
                    temporalDepthRejectEnd,
                    temporalTeleportDistance);
            }
        } else {
            if (historyWasValid) {
                ++state.temporalResets;
            }
            state.temporalHistoryValid = false;
            state.previousCamera = {};
        }

        auto* blurTarget = state.glareTargetB.Get();
        context->OMSetRenderTargets(1, &blurTarget, nullptr);
        context->PSSetShader(
            state.blurHorizontalShader.Get(),
            nullptr,
            0);
        std::array<ID3D11ShaderResourceView*, 2> blurInputs{
            resolvedGlareSource,
            state.receiverDepthSource.Get()
        };
        context->PSSetShaderResources(
            0,
            static_cast<UINT>(blurInputs.size()),
            blurInputs.data());
        context->Draw(3, 0);

        blurTarget = state.glareTargetA.Get();
        context->OMSetRenderTargets(1, &blurTarget, nullptr);
        context->PSSetShader(
            state.blurVerticalShader.Get(),
            nullptr,
            0);
        blurInputs[0] = state.glareSourceB.Get();
        context->PSSetShaderResources(
            0,
            static_cast<UINT>(blurInputs.size()),
            blurInputs.data());
        context->Draw(3, 0);

        ID3D11ShaderResourceView* filteredGlareSource =
            state.glareSourceA.Get();

        bindFullscreenState(
            state,
            context,
            static_cast<float>(state.fullWidth),
            static_cast<float>(state.fullHeight));
        auto* rawOutput = outputTarget.Get();
        context->OMSetRenderTargets(1, &rawOutput, nullptr);
        context->OMSetBlendState(nullptr, blendFactor, 0xFFFFFFFFu);
        context->PSSetShader(state.compositeShader.Get(), nullptr, 0);
        std::array<ID3D11ShaderResourceView*, 5> compositeInputs{
            filteredGlareSource,
            state.receiverDepthSource.Get(),
            inputs[0].Get(),
            sceneColor.Get(),
            resolvedGlareSource
        };
        context->PSSetShaderResources(
            0,
            static_cast<UINT>(compositeInputs.size()),
            compositeInputs.data());
        std::array<ID3D11Buffer*, 2> compositeConstants{
            constants[0].Get(),
            state.samplingConstants.Get()
        };
        context->PSSetConstantBuffers(
            0,
            static_cast<UINT>(compositeConstants.size()),
            compositeConstants.data());
        context->Draw(3, 0);

        constexpr std::array<ID3D11ShaderResourceView*, 5> nullInputs{};
        context->PSSetShaderResources(
            0,
            static_cast<UINT>(nullInputs.size()),
            nullInputs.data());
        state.lastResult = S_OK;
        const auto completedDraws = draws.fetch_add(
                                        1,
                                        std::memory_order_relaxed) +
            1;
        if (!firstDrawReported.exchange(
                true,
                std::memory_order_acq_rel)) {
            const auto froxel = state.froxelVolume.snapshot();
            logging::info(
                "Issued first dual-band scalar VLS frame: output={}x{}, glare={}x{}/R16F, froxel={}x{}x{}/format{}, volumeDispatches={}, detailSamples=64, detailWeight={}, densityNoiseScale=0.0125, densityContribution=0.5, applyThreshold=0.0078125, volume=[gamma=1.8,gain=0.35], shafts=[gamma=1.2,gain=0.75,contrastFloor=0.01], phase=view-neutral, shadows=DFLight-cascade, filters=temporal+bilateral, composite=engine-fogged-scene-plus-volume-plus-local-shafts, frame={}, temporalFrames={}, historyValid={}.",
                state.fullWidth,
                state.fullHeight,
                state.halfWidth,
                state.halfHeight,
                froxel.width,
                froxel.height,
                froxel.depth,
                froxel.format,
                froxel.dispatches,
                detailedShaftWeight,
                completedDraws,
                state.temporalFrames,
                state.temporalHistoryValid);
        }
    }

    SunbeamsOwnedRendererSnapshot
        sunbeamsOwnedRendererSnapshot() noexcept
    {
        auto& state = runtime();
        std::scoped_lock lock(state.mutex);
        const auto froxel = state.froxelVolume.snapshot();
        return {
            .enabled = rendererEnabled.load(std::memory_order_acquire),
            .preparationAttempted = state.preparationAttempted,
            .shadersReady = state.shadersReady,
            .resourcesReady = state.resourcesReady,
            .temporalHistoryValid = state.temporalHistoryValid,
            .firstDrawReported = firstDrawReported.load(
                std::memory_order_acquire),
            .lastResult = state.lastResult,
            .attempts = attempts.load(std::memory_order_relaxed),
            .draws = draws.load(std::memory_order_relaxed),
            .failures = failures.load(std::memory_order_relaxed),
            .temporalFrames = state.temporalFrames,
            .temporalResets = state.temporalResets,
            .fullWidth = state.fullWidth,
            .fullHeight = state.fullHeight,
            .halfWidth = state.halfWidth,
            .halfHeight = state.halfHeight,
            .froxelWidth = froxel.width,
            .froxelHeight = froxel.height,
            .froxelDepth = froxel.depth,
            .froxelFormat = froxel.format,
            .froxelDispatches = froxel.dispatches
        };
    }
}
