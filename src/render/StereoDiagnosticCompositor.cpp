#include "PCH.h"

#include "render/StereoDiagnosticCompositor.h"

#include "render/D3D11Bootstrap.h"
#include "render/D3D11StateGuard.h"
#include "render/DFLightShadowDiagnostic.h"
#include "render/DepthResourceDiagnostic.h"
#include "render/GfsdkResourceProbe.h"
#include "render/StereoCamera.h"
#include "render/StereoDiagnosticShaders.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <cstring>

namespace godrays::render
{
    namespace
    {
        struct DepthDiagnosticConstants
        {
            float inverseComposite[2][16]{};
            float inversePrimary[16]{};
            float origin[2][4]{};
            float parameters[4]{};
        };

        static_assert(sizeof(DepthDiagnosticConstants) == 240);
        static_assert(sizeof(DepthDiagnosticConstants) % 16 == 0);

        // Explicit diagnostic modes preserve the proven reconstruction-only
        // probe while the live DFLight coordinate contract is qualified. The
        // mode selector and grid branch are removed when projection is proven.
        constexpr float diagnosticModeDFLightProjection = 1.0f;
        constexpr float diagnosticModeAbsoluteWorldGrid = 2.0f;
        constexpr float activeDiagnosticMode =
            diagnosticModeDFLightProjection;
        constexpr std::size_t maximumValidatedShadowResources = 8;

        struct Runtime
        {
            std::mutex mutex;
            Microsoft::WRL::ComPtr<ID3D11Device> device;
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
            Microsoft::WRL::ComPtr<ID3D11VertexShader> vertexShader;
            Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader;
            Microsoft::WRL::ComPtr<ID3D11BlendState> blendState;
            Microsoft::WRL::ComPtr<ID3D11DepthStencilState> depthState;
            Microsoft::WRL::ComPtr<ID3D11RasterizerState> rasterState;
            Microsoft::WRL::ComPtr<ID3D11SamplerState> depthSampler;
            Microsoft::WRL::ComPtr<ID3D11Buffer> diagnosticConstants;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shadowResource;
            std::array<ID3D11ShaderResourceView*,
                maximumValidatedShadowResources> validatedShadowResources{};
            std::size_t validatedShadowResourceCount{};
            Microsoft::WRL::ComPtr<ID3D11Texture2D> targetTexture;
            Microsoft::WRL::ComPtr<ID3D11RenderTargetView> targetView;
            bool initialized{};
            bool initializationFailed{};
            bool shadowResourceRejected{};
            std::uint32_t targetWidth{};
            std::uint32_t targetHeight{};
            DXGI_FORMAT targetFormat = DXGI_FORMAT_UNKNOWN;
            HRESULT lastResult = S_OK;
        };

        Runtime& runtime() noexcept
        {
            static Runtime value;
            return value;
        }

        std::atomic<std::uint64_t> renderAttempts{};
        std::atomic<std::uint64_t> suppressedDraws{};
        std::atomic<std::uint64_t> successfulDraws{};
        std::atomic<std::uint64_t> failedDraws{};
        std::atomic<std::uint64_t> shadowSampleDraws{};
        std::atomic<bool> overlayEnabled{};

        [[nodiscard]] DXGI_FORMAT renderTargetFormat(
            DXGI_FORMAT format) noexcept
        {
            switch (format) {
            case DXGI_FORMAT_R8G8B8A8_TYPELESS:
                return DXGI_FORMAT_R8G8B8A8_UNORM;
            case DXGI_FORMAT_B8G8R8A8_TYPELESS:
                return DXGI_FORMAT_B8G8R8A8_UNORM;
            case DXGI_FORMAT_B8G8R8X8_TYPELESS:
                return DXGI_FORMAT_B8G8R8X8_UNORM;
            case DXGI_FORMAT_R16G16B16A16_TYPELESS:
                return DXGI_FORMAT_R16G16B16A16_FLOAT;
            default:
                return format;
            }
        }

        [[nodiscard]] HRESULT compileShader(
            const char* source,
            const char* sourceName,
            const char* target,
            Microsoft::WRL::ComPtr<ID3DBlob>& bytecode) noexcept
        {
            Microsoft::WRL::ComPtr<ID3DBlob> errors;
            const auto result = D3DCompile(
                source,
                std::strlen(source),
                sourceName,
                nullptr,
                nullptr,
                "main",
                target,
                D3DCOMPILE_ENABLE_STRICTNESS |
                    D3DCOMPILE_WARNINGS_ARE_ERRORS,
                0,
                bytecode.ReleaseAndGetAddressOf(),
                errors.GetAddressOf());
            if (FAILED(result) && errors) {
                logging::error(
                    "Stereo diagnostic shader compilation failed [{}]: {}",
                    sourceName,
                    static_cast<const char*>(errors->GetBufferPointer()));
            }
            return result;
        }

        [[nodiscard]] bool initialize(
            Runtime& state,
            ID3D11Texture2D* texture) noexcept
        {
            if (state.initialized) {
                return true;
            }
            if (state.initializationFailed || !texture) {
                return false;
            }

            texture->GetDevice(state.device.GetAddressOf());
            if (!state.device) {
                state.lastResult = E_POINTER;
                state.initializationFailed = true;
                return false;
            }
            state.device->GetImmediateContext(state.context.GetAddressOf());
            const auto bootstrap = d3d11BootstrapSnapshot();
            if (!state.context || !bootstrap.deviceCaptured ||
                bootstrap.device != reinterpret_cast<std::uintptr_t>(
                    state.device.Get()) ||
                bootstrap.immediateContext != reinterpret_cast<std::uintptr_t>(
                    state.context.Get())) {
                state.lastResult = E_NOINTERFACE;
                state.initializationFailed = true;
                logging::critical(
                    "Stereo diagnostic rejected a submitted texture outside the captured FO4VR D3D11 device/context.");
                return false;
            }

            Microsoft::WRL::ComPtr<ID3DBlob> vertexBytecode;
            auto result = compileShader(
                stereo_diagnostic_shaders::vertex,
                "FO4VRGodraysStereoDiagnosticVS",
                "vs_5_0",
                vertexBytecode);
            if (SUCCEEDED(result)) {
                result = state.device->CreateVertexShader(
                    vertexBytecode->GetBufferPointer(),
                    vertexBytecode->GetBufferSize(),
                    nullptr,
                    state.vertexShader.GetAddressOf());
            }

            Microsoft::WRL::ComPtr<ID3DBlob> pixelBytecode;
            if (SUCCEEDED(result)) {
                result = compileShader(
                    stereo_diagnostic_shaders::pixel,
                    "FO4VRGodraysStereoDiagnosticPS",
                    "ps_5_0",
                    pixelBytecode);
            }
            if (SUCCEEDED(result)) {
                result = state.device->CreatePixelShader(
                    pixelBytecode->GetBufferPointer(),
                    pixelBytecode->GetBufferSize(),
                    nullptr,
                    state.pixelShader.GetAddressOf());
            }

            D3D11_BLEND_DESC blend{};
            blend.RenderTarget[0].BlendEnable = TRUE;
            blend.RenderTarget[0].SrcBlend = D3D11_BLEND_SRC_ALPHA;
            blend.RenderTarget[0].DestBlend = D3D11_BLEND_INV_SRC_ALPHA;
            blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
            blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ONE;
            blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_INV_SRC_ALPHA;
            blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            blend.RenderTarget[0].RenderTargetWriteMask =
                D3D11_COLOR_WRITE_ENABLE_ALL;
            if (SUCCEEDED(result)) {
                result = state.device->CreateBlendState(
                    &blend,
                    state.blendState.GetAddressOf());
            }

            D3D11_DEPTH_STENCIL_DESC depth{};
            depth.DepthEnable = FALSE;
            depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
            if (SUCCEEDED(result)) {
                result = state.device->CreateDepthStencilState(
                    &depth,
                    state.depthState.GetAddressOf());
            }

            D3D11_RASTERIZER_DESC rasterizer{};
            rasterizer.FillMode = D3D11_FILL_SOLID;
            rasterizer.CullMode = D3D11_CULL_NONE;
            rasterizer.DepthClipEnable = TRUE;
            rasterizer.MultisampleEnable = TRUE;
            if (SUCCEEDED(result)) {
                result = state.device->CreateRasterizerState(
                    &rasterizer,
                    state.rasterState.GetAddressOf());
            }

            D3D11_SAMPLER_DESC sampler{};
            sampler.Filter = D3D11_FILTER_MIN_MAG_MIP_POINT;
            sampler.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampler.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampler.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
            sampler.ComparisonFunc = D3D11_COMPARISON_NEVER;
            sampler.MinLOD = 0.0f;
            sampler.MaxLOD = D3D11_FLOAT32_MAX;
            if (SUCCEEDED(result)) {
                result = state.device->CreateSamplerState(
                    &sampler,
                    state.depthSampler.GetAddressOf());
            }

            D3D11_BUFFER_DESC constants{};
            constants.ByteWidth = sizeof(DepthDiagnosticConstants);
            constants.Usage = D3D11_USAGE_DYNAMIC;
            constants.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            constants.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            if (SUCCEEDED(result)) {
                result = state.device->CreateBuffer(
                    &constants,
                    nullptr,
                    state.diagnosticConstants.GetAddressOf());
            }

            state.lastResult = result;
            state.initialized = SUCCEEDED(result) &&
                state.vertexShader && state.pixelShader &&
                state.blendState && state.depthState && state.rasterState &&
                state.depthSampler && state.diagnosticConstants;
            state.initializationFailed = !state.initialized;
            if (!state.initialized) {
                logging::critical(
                    "Stereo diagnostic D3D11 resource initialization failed (HRESULT=0x{:08X}).",
                    static_cast<std::uint32_t>(result));
                return false;
            }

            logging::info(
                "Stereo depth-reconstruction shaders and fixed-function state initialized on the captured FO4VR device.");
            return true;
        }

        [[nodiscard]] bool uploadDiagnosticConstants(
            Runtime& state,
            const StereoCameraSnapshot& camera,
            const SceneDepthFrame& depth,
            bool shadowProjectionReady) noexcept
        {
            D3D11_MAPPED_SUBRESOURCE mapped{};
            const auto result = state.context->Map(
                state.diagnosticConstants.Get(),
                0,
                D3D11_MAP_WRITE_DISCARD,
                0,
                &mapped);
            state.lastResult = result;
            if (FAILED(result) || !mapped.pData) {
                return false;
            }

            auto* constants = static_cast<DepthDiagnosticConstants*>(
                mapped.pData);
            *constants = {};
            for (std::size_t eye = 0; eye < 2; ++eye) {
                std::copy(
                    camera.inverseComposite[eye].begin(),
                    camera.inverseComposite[eye].end(),
                    constants->inverseComposite[eye]);
                std::copy(
                    camera.origin[eye].begin(),
                    camera.origin[eye].end(),
                    constants->origin[eye]);
            }
            std::copy(
                camera.inversePrimary.begin(),
                camera.inversePrimary.end(),
                constants->inversePrimary);
            constants->parameters[0] = static_cast<float>(depth.comparison);
            constants->parameters[1] = static_cast<float>(depth.width);
            constants->parameters[2] = static_cast<float>(depth.height);
            constants->parameters[3] = shadowProjectionReady ?
                activeDiagnosticMode : 0.0f;
            state.context->Unmap(state.diagnosticConstants.Get(), 0);
            return true;
        }

        [[nodiscard]] bool ensureQualifiedShadowResource(
            Runtime& state,
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> candidate) noexcept
        {
            if (state.shadowResourceRejected || !candidate) {
                return false;
            }

            if (candidate.Get() == state.shadowResource.Get()) {
                return true;
            }

            const auto alreadyValidated = std::find(
                state.validatedShadowResources.begin(),
                state.validatedShadowResources.begin() +
                    state.validatedShadowResourceCount,
                candidate.Get()) !=
                state.validatedShadowResources.begin() +
                    state.validatedShadowResourceCount;
            if (alreadyValidated) {
                state.shadowResource = std::move(candidate);
                return true;
            }

            Microsoft::WRL::ComPtr<ID3D11Device> resourceDevice;
            candidate->GetDevice(resourceDevice.GetAddressOf());
            D3D11_SHADER_RESOURCE_VIEW_DESC description{};
            candidate->GetDesc(&description);
            if (resourceDevice.Get() != state.device.Get() ||
                description.Format != DXGI_FORMAT_R16_UNORM ||
                description.ViewDimension !=
                    D3D11_SRV_DIMENSION_TEXTURE2DARRAY ||
                description.Texture2DArray.MostDetailedMip != 0 ||
                description.Texture2DArray.MipLevels != 1 ||
                description.Texture2DArray.FirstArraySlice != 0 ||
                description.Texture2DArray.ArraySize != 4) {
                state.shadowResourceRejected = true;
                state.lastResult = E_INVALIDARG;
                logging::critical(
                    "Stereo diagnostic rejected the qualified DFLight shadow SRV at its consumer boundary.");
                return false;
            }

            if (state.validatedShadowResourceCount >=
                state.validatedShadowResources.size()) {
                state.shadowResourceRejected = true;
                state.lastResult = E_BOUNDS;
                logging::critical(
                    "Stereo diagnostic exhausted its bounded qualified DFLight shadow SRV set.");
                return false;
            }

            state.validatedShadowResources[
                state.validatedShadowResourceCount++] = candidate.Get();
            state.shadowResource = std::move(candidate);
            logging::info(
                "Stereo diagnostic accepted qualified DFLight shadow array SRV 0x{:X} ({}/{} bounded resources).",
                reinterpret_cast<std::uintptr_t>(
                    state.shadowResource.Get()),
                state.validatedShadowResourceCount,
                state.validatedShadowResources.size());
            return true;
        }

        [[nodiscard]] bool ensureTarget(
            Runtime& state,
            ID3D11Texture2D* texture,
            const D3D11_TEXTURE2D_DESC& description) noexcept
        {
            if (state.targetTexture.Get() == texture && state.targetView) {
                return true;
            }
            if (!texture || description.Width == 0 ||
                description.Height == 0 || description.ArraySize != 1 ||
                description.MipLevels == 0 ||
                description.SampleDesc.Count == 0 ||
                (description.BindFlags & D3D11_BIND_RENDER_TARGET) == 0) {
                state.lastResult = E_INVALIDARG;
                return false;
            }

            Microsoft::WRL::ComPtr<ID3D11Device> textureDevice;
            texture->GetDevice(textureDevice.GetAddressOf());
            if (textureDevice.Get() != state.device.Get()) {
                state.lastResult = E_NOINTERFACE;
                return false;
            }

            Microsoft::WRL::ComPtr<ID3D11RenderTargetView> target;
            auto result = state.device->CreateRenderTargetView(
                texture,
                nullptr,
                target.GetAddressOf());
            if (FAILED(result)) {
                D3D11_RENDER_TARGET_VIEW_DESC view{};
                view.Format = renderTargetFormat(description.Format);
                view.ViewDimension = description.SampleDesc.Count > 1 ?
                    D3D11_RTV_DIMENSION_TEXTURE2DMS :
                    D3D11_RTV_DIMENSION_TEXTURE2D;
                view.Texture2D.MipSlice = 0;
                result = state.device->CreateRenderTargetView(
                    texture,
                    &view,
                    target.ReleaseAndGetAddressOf());
            }
            state.lastResult = result;
            if (FAILED(result) || !target) {
                return false;
            }

            state.targetTexture = texture;
            state.targetView = std::move(target);
            state.targetWidth = description.Width;
            state.targetHeight = description.Height;
            state.targetFormat = description.Format;
            logging::info(
                "Stereo diagnostic acquired submitted atlas RTV: {}x{}, format={}, samples={}, bindFlags=0x{:X}.",
                description.Width,
                description.Height,
                static_cast<std::uint32_t>(description.Format),
                description.SampleDesc.Count,
                description.BindFlags);
            return true;
        }

        void reportDrawFailure(Runtime& state, const char* reason) noexcept
        {
            const auto failure = failedDraws.fetch_add(
                1,
                std::memory_order_relaxed) + 1;
            if (failure <= 4 || failure % 600 == 0) {
                logging::warn(
                    "Stereo diagnostic draw unavailable: {} (HRESULT=0x{:08X}, failure={}).",
                    reason,
                    static_cast<std::uint32_t>(state.lastResult),
                    failure);
            }
        }
    }

    void setStereoDiagnosticOverlayEnabled(const bool enabled) noexcept
    {
        overlayEnabled.store(enabled, std::memory_order_release);
    }

    void renderStereoDiagnostic(ID3D11Texture2D* texture) noexcept
    {
        renderAttempts.fetch_add(1, std::memory_order_relaxed);
        if (!texture) {
            failedDraws.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        try {
            D3D11_TEXTURE2D_DESC description{};
            texture->GetDesc(&description);
            const auto depth = acquireDepthForSubmittedTarget(
                texture,
                description);
            (void)runGfsdkResourceProbeOnRendererThread(
                capturedD3D11Context(),
                texture,
                depth.view.Get(),
                depth.frameEpoch);
            if (!overlayEnabled.load(std::memory_order_acquire)) {
                suppressedDraws.fetch_add(1, std::memory_order_relaxed);
                return;
            }

            auto& state = runtime();
            std::scoped_lock lock(state.mutex);
            if (!initialize(state, texture)) {
                reportDrawFailure(state, "renderer initialization failed");
                return;
            }

            if (!ensureTarget(state, texture, description)) {
                reportDrawFailure(state, "submitted texture is not a usable render target");
                return;
            }

            if (!depth) {
                state.lastResult = E_PENDING;
                reportDrawFailure(
                    state,
                    "matching current-frame atlas depth is unavailable");
                return;
            }
            const auto camera = captureStereoCameraSnapshot();
            if (!camera.valid) {
                state.lastResult = E_PENDING;
                reportDrawFailure(
                    state,
                    "validated current stereo camera is unavailable");
                return;
            }
            DFLightGpuBindingSnapshot gpuBinding;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>
                pairedShadowResource;
            Microsoft::WRL::ComPtr<ID3D11SamplerState>
                pairedComparisonSampler;
            Microsoft::WRL::ComPtr<ID3D11Buffer>
                pairedNativeDFLightConstantBuffer;
            Microsoft::WRL::ComPtr<ID3D11Buffer>
                pairedNativeStereoConstantBuffer;
            Microsoft::WRL::ComPtr<ID3D11Buffer>
                pairedNativeCameraConstantBuffer;
            const auto resourceCaptured =
                acquireDFLightGpuBoundShadowResource(
                    gpuBinding,
                    pairedShadowResource,
                    pairedComparisonSampler,
                    pairedNativeDFLightConstantBuffer,
                    pairedNativeStereoConstantBuffer,
                    pairedNativeCameraConstantBuffer);
            const auto shadowProjectionReady = resourceCaptured &&
                ensureQualifiedShadowResource(
                    state,
                    std::move(pairedShadowResource));
            if (!uploadDiagnosticConstants(
                    state,
                    camera,
                    depth,
                    shadowProjectionReady)) {
                reportDrawFailure(
                    state,
                    "stereo reconstruction constant upload failed");
                return;
            }

            D3D11StateGuard guard(state.context.Get());
            auto* target = state.targetView.Get();
            state.context->OMSetRenderTargets(1, &target, nullptr);
            state.context->IASetInputLayout(nullptr);
            state.context->IASetPrimitiveTopology(
                D3D11_PRIMITIVE_TOPOLOGY_TRIANGLELIST);
            state.context->VSSetShader(
                state.vertexShader.Get(),
                nullptr,
                0);
            state.context->PSSetShader(
                state.pixelShader.Get(),
                nullptr,
                0);
            const std::array<ID3D11ShaderResourceView*, 2> pixelResources{
                depth.view.Get(),
                state.shadowResource.Get()
            };
            state.context->PSSetShaderResources(
                0,
                static_cast<UINT>(pixelResources.size()),
                pixelResources.data());
            const std::array<ID3D11SamplerState*, 2> pixelSamplers{
                state.depthSampler.Get(),
                pairedComparisonSampler.Get()
            };
            state.context->PSSetSamplers(
                0,
                static_cast<UINT>(pixelSamplers.size()),
                pixelSamplers.data());
            auto* constants = state.diagnosticConstants.Get();
            state.context->PSSetConstantBuffers(
                0,
                1,
                &constants);
            if (shadowProjectionReady) {
                auto* nativeDFLightConstants =
                    pairedNativeDFLightConstantBuffer.Get();
                auto* nativeStereoConstants =
                    pairedNativeStereoConstantBuffer.Get();
                auto* nativeCameraConstants =
                    pairedNativeCameraConstantBuffer.Get();
                state.context->PSSetConstantBuffers(
                    2,
                    1,
                    &nativeDFLightConstants);
                state.context->PSSetConstantBuffers(
                    8,
                    1,
                    &nativeStereoConstants);
                state.context->PSSetConstantBuffers(
                    12,
                    1,
                    &nativeCameraConstants);
            }
            state.context->GSSetShader(nullptr, nullptr, 0);
            state.context->HSSetShader(nullptr, nullptr, 0);
            state.context->DSSetShader(nullptr, nullptr, 0);
            constexpr FLOAT blendFactor[4]{};
            state.context->OMSetBlendState(
                state.blendState.Get(),
                blendFactor,
                0xFFFFFFFFu);
            state.context->OMSetDepthStencilState(
                state.depthState.Get(),
                0);
            state.context->RSSetState(state.rasterState.Get());
            const D3D11_VIEWPORT viewport{
                .TopLeftX = 0.0f,
                .TopLeftY = 0.0f,
                .Width = static_cast<FLOAT>(description.Width),
                .Height = static_cast<FLOAT>(description.Height),
                .MinDepth = 0.0f,
                .MaxDepth = 1.0f
            };
            state.context->RSSetViewports(1, &viewport);
            state.context->SetPredication(nullptr, FALSE);
            state.context->Draw(3, 0);
            constexpr std::array<ID3D11ShaderResourceView*, 2>
                nullResources{};
            state.context->PSSetShaderResources(
                0,
                static_cast<UINT>(nullResources.size()),
                nullResources.data());
            if (shadowProjectionReady) {
                const auto shadowDraw = shadowSampleDraws.fetch_add(
                                            1,
                                            std::memory_order_relaxed) +
                    1;
                if (shadowDraw == 1) {
                    logging::info(
                        "Issued first GPU-bound stereo shadow draw with native b2/b8/b12 constants and comparison sampler: binding={}, resourceIndex={}, samplerIndex={}, samplerFilter={}, comparison={}, qualified slices=0/1.",
                        gpuBinding.bindingId,
                        gpuBinding.qualifiedShadowResourceIndex,
                        gpuBinding.qualifiedComparisonSamplerIndex,
                        gpuBinding.comparisonSamplerFilter,
                        gpuBinding.comparisonFunction);
                }
            }
            const auto draw = successfulDraws.fetch_add(
                1,
                std::memory_order_relaxed) + 1;
            if (draw == 1) {
                logging::info(
                    "Issued first stereo draw with native DFLight input coordinates and 16-tap comparison filtering: epoch={}, depth={}x{}, comparison={}, determinant=[{},{}].",
                    depth.frameEpoch,
                    depth.width,
                    depth.height,
                    depth.comparison,
                    camera.determinant[0],
                    camera.determinant[1]);
            }
        } catch (const std::exception& error) {
            failedDraws.fetch_add(1, std::memory_order_relaxed);
            logging::error(
                "Stereo diagnostic contained a C++ exception: {}",
                error.what());
        } catch (...) {
            failedDraws.fetch_add(1, std::memory_order_relaxed);
            logging::error(
                "Stereo diagnostic contained an unknown C++ exception.");
        }
    }

    StereoDiagnosticSnapshot stereoDiagnosticSnapshot() noexcept
    {
        auto& state = runtime();
        std::scoped_lock lock(state.mutex);
        return {
            .enabled = overlayEnabled.load(std::memory_order_acquire),
            .initialized = state.initialized,
            .initializationFailed = state.initializationFailed,
            .renderAttempts = renderAttempts.load(std::memory_order_relaxed),
            .suppressedDraws = suppressedDraws.load(
                std::memory_order_relaxed),
            .successfulDraws = successfulDraws.load(std::memory_order_relaxed),
            .failedDraws = failedDraws.load(std::memory_order_relaxed),
            .shadowSampleDraws = shadowSampleDraws.load(
                std::memory_order_relaxed),
            .shadowResourceReady = static_cast<bool>(state.shadowResource),
            .targetWidth = state.targetWidth,
            .targetHeight = state.targetHeight,
            .targetFormat = static_cast<std::uint32_t>(state.targetFormat),
            .lastResult = state.lastResult
        };
    }
}
