#include "PCH.h"

#include "render/GfsdkLateComposite.h"

#include "render/D3D11Bootstrap.h"
#include "render/D3D11StateGuard.h"
#include "render/DepthResourceDiagnostic.h"
#include "render/GfsdkLateCompositeShaders.h"
#include "render/GfsdkResourceProbe.h"
#include "render/ShadowResourceDiagnostic.h"
#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <array>
#include <cstring>

#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

namespace godrays::render
{
    namespace
    {
        constexpr std::uintptr_t waitForStereoWorkCallsiteRva =
            0x0284EC8F;
        constexpr std::uintptr_t waitForStereoWorkTargetRva =
            0x028BBAC0;
        constexpr std::size_t callsitePrefixSize = 3;
        constexpr std::array<std::uint8_t, 5> originalWaitCall{
            0xE8, 0x2C, 0xCE, 0x06, 0x00
        };
        constexpr std::array<std::uint8_t, 15> waitCallBoundary{
            0x48, 0x8B, 0xCB,
            0xE8, 0x2C, 0xCE, 0x06, 0x00,
            0x48, 0x39, 0x2D, 0x6D, 0x7F, 0x03, 0x04
        };
        constexpr std::array<std::uint8_t, 4> waitTargetPrologue{
            0x48, 0x83, 0xC1, 0x50
        };
        // The retained world-volume pass owns the current visible shafts.
        // Keep the late GFSDK hook installed for exact call-boundary
        // telemetry, but do not touch the engine HDR target in this
        // controlled isolation candidate.
        constexpr bool lateCompositeVisibleForCurrentRuntime = false;

        using WaitForStereoWork = void (*)(void* coordinator);
        using Microsoft::WRL::ComPtr;

        struct Runtime
        {
            std::mutex mutex;
            ComPtr<ID3D11Device> device;
            ComPtr<ID3D11DeviceContext> context;
            ComPtr<ID3D11VertexShader> vertexShader;
            ComPtr<ID3D11PixelShader> pixelShader;
            ComPtr<ID3D11BlendState> blendState;
            ComPtr<ID3D11DepthStencilState> depthState;
            ComPtr<ID3D11RasterizerState> rasterState;
            bool initialized{};
            bool initializationFailed{};
            std::uint32_t targetWidth{};
            std::uint32_t targetHeight{};
            DXGI_FORMAT targetFormat = DXGI_FORMAT_UNKNOWN;
            HRESULT lastResult = E_PENDING;
        };

        Runtime& runtime() noexcept
        {
            static Runtime value;
            return value;
        }

        std::mutex installMutex;
        std::atomic_bool installed{};
        std::atomic_uint64_t hookInvocations{};
        std::atomic_uint64_t frameAttempts{};
        std::atomic_uint64_t framesComposited{};
        std::atomic_uint64_t frameUnavailable{};
        std::atomic_uint64_t targetUnavailable{};
        std::atomic_uint64_t targetRejected{};
        std::atomic_uint64_t drawFailures{};
        std::atomic_bool firstTargetUnavailableLogged{};
        std::atomic_bool firstTargetRejectedLogged{};
        std::atomic_bool firstDrawLogged{};
        std::atomic_bool firstSuppressedDrawLogged{};
        std::uintptr_t callsite{};
        std::uintptr_t originalTarget{};
        WaitForStereoWork originalWaitForStereoWork{};
        runtime::ExecutableCallPatch callPatch;

        HRESULT compileShader(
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
            if (FAILED(result) && errors) {
                logging::error(
                    "Late GFSDK composite shader compilation failed [{}]: {}",
                    sourceName,
                    static_cast<const char*>(errors->GetBufferPointer()));
            }
            return result;
        }

        bool initialize(Runtime& state, ID3D11Device* device) noexcept
        {
            if (state.initialized) {
                return state.device.Get() == device;
            }
            if (state.initializationFailed || !device) {
                return false;
            }

            state.device = device;
            device->GetImmediateContext(state.context.GetAddressOf());
            if (!state.context ||
                capturedD3D11Device() != device ||
                capturedD3D11Context() != state.context.Get()) {
                state.lastResult = E_NOINTERFACE;
                state.initializationFailed = true;
                return false;
            }

            ComPtr<ID3DBlob> vertexBytecode;
            auto result = compileShader(
                gfsdk_late_composite_shaders::vertex,
                "FO4VRGodraysLateCompositeVS",
                "vs_5_0",
                vertexBytecode);
            if (SUCCEEDED(result)) {
                result = device->CreateVertexShader(
                    vertexBytecode->GetBufferPointer(),
                    vertexBytecode->GetBufferSize(),
                    nullptr,
                    state.vertexShader.GetAddressOf());
            }

            ComPtr<ID3DBlob> pixelBytecode;
            if (SUCCEEDED(result)) {
                result = compileShader(
                    gfsdk_late_composite_shaders::pixel,
                    "FO4VRGodraysLateCompositePS",
                    "ps_5_0",
                    pixelBytecode);
            }
            if (SUCCEEDED(result)) {
                result = device->CreatePixelShader(
                    pixelBytecode->GetBufferPointer(),
                    pixelBytecode->GetBufferSize(),
                    nullptr,
                    state.pixelShader.GetAddressOf());
            }

            D3D11_BLEND_DESC blend{};
            blend.RenderTarget[0].BlendEnable = TRUE;
            blend.RenderTarget[0].SrcBlend = D3D11_BLEND_ONE;
            blend.RenderTarget[0].DestBlend = D3D11_BLEND_ONE;
            blend.RenderTarget[0].BlendOp = D3D11_BLEND_OP_ADD;
            blend.RenderTarget[0].SrcBlendAlpha = D3D11_BLEND_ZERO;
            blend.RenderTarget[0].DestBlendAlpha = D3D11_BLEND_ONE;
            blend.RenderTarget[0].BlendOpAlpha = D3D11_BLEND_OP_ADD;
            blend.RenderTarget[0].RenderTargetWriteMask =
                D3D11_COLOR_WRITE_ENABLE_RED |
                D3D11_COLOR_WRITE_ENABLE_GREEN |
                D3D11_COLOR_WRITE_ENABLE_BLUE;
            if (SUCCEEDED(result)) {
                result = device->CreateBlendState(
                    &blend,
                    state.blendState.GetAddressOf());
            }

            D3D11_DEPTH_STENCIL_DESC depth{};
            depth.DepthEnable = FALSE;
            depth.DepthWriteMask = D3D11_DEPTH_WRITE_MASK_ZERO;
            depth.DepthFunc = D3D11_COMPARISON_ALWAYS;
            if (SUCCEEDED(result)) {
                result = device->CreateDepthStencilState(
                    &depth,
                    state.depthState.GetAddressOf());
            }

            D3D11_RASTERIZER_DESC rasterizer{};
            rasterizer.FillMode = D3D11_FILL_SOLID;
            rasterizer.CullMode = D3D11_CULL_NONE;
            rasterizer.DepthClipEnable = TRUE;
            if (SUCCEEDED(result)) {
                result = device->CreateRasterizerState(
                    &rasterizer,
                    state.rasterState.GetAddressOf());
            }

            state.lastResult = result;
            state.initialized = SUCCEEDED(result) &&
                state.vertexShader && state.pixelShader &&
                state.blendState && state.depthState && state.rasterState;
            state.initializationFailed = !state.initialized;
            if (!state.initialized) {
                logging::critical(
                    "Late GFSDK HDR composite resource initialization failed (HRESULT=0x{:08X}).",
                    static_cast<std::uint32_t>(result));
                return false;
            }

            logging::info(
                "Prepared late GFSDK HDR additive compositor on the captured FO4VR D3D11 device.");
            return true;
        }

        void renderLateComposite() noexcept
        {
            if (!lateCompositeVisibleForCurrentRuntime) {
                if (!firstSuppressedDrawLogged.exchange(
                        true,
                        std::memory_order_acq_rel)) {
                    logging::info(
                        "Late GFSDK HDR composition is isolated: the verified renderer-tail hook remains active, but no HDR target access or draw is permitted.");
                }
                return;
            }
            frameAttempts.fetch_add(1, std::memory_order_relaxed);
            const auto epoch = currentDepthResourceFrameEpoch();
            GfsdkVisibleLightingFrame frame;
            if (!acquireGfsdkVisibleLightingFrame(epoch, frame)) {
                frameUnavailable.fetch_add(1, std::memory_order_relaxed);
                return;
            }

            auto& state = runtime();
            std::unique_lock lock(state.mutex, std::try_to_lock);
            if (!lock.owns_lock() || !state.initialized || !state.context) {
                drawFailures.fetch_add(1, std::memory_order_relaxed);
                return;
            }

            ID3D11RenderTargetView* rawTarget{};
            state.context->OMGetRenderTargets(1, &rawTarget, nullptr);
            ComPtr<ID3D11RenderTargetView> target;
            target.Attach(rawTarget);
            if (!target) {
                targetUnavailable.fetch_add(1, std::memory_order_relaxed);
                if (!firstTargetUnavailableLogged.exchange(
                        true,
                        std::memory_order_acq_rel)) {
                    logging::warn(
                        "Late GFSDK composite found no bound HDR render target at the verified FO4VR renderer-tail boundary.");
                }
                return;
            }

            ID3D11Resource* rawResource{};
            target->GetResource(&rawResource);
            ComPtr<ID3D11Resource> resource;
            resource.Attach(rawResource);
            ComPtr<ID3D11Texture2D> texture;
            D3D11_RENDER_TARGET_VIEW_DESC viewDescription{};
            target->GetDesc(&viewDescription);
            D3D11_TEXTURE2D_DESC textureDescription{};
            if (!resource || FAILED(resource.As(&texture)) || !texture) {
                state.lastResult = E_NOINTERFACE;
                targetRejected.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            texture->GetDesc(&textureDescription);
            state.targetWidth = textureDescription.Width;
            state.targetHeight = textureDescription.Height;
            state.targetFormat = textureDescription.Format;
            const auto validTarget =
                textureDescription.Width == frame.perEyeWidth * 2u &&
                textureDescription.Height == frame.perEyeHeight &&
                textureDescription.MipLevels == 1 &&
                textureDescription.ArraySize == 1 &&
                textureDescription.Format == DXGI_FORMAT_R11G11B10_FLOAT &&
                textureDescription.SampleDesc.Count == 1 &&
                (textureDescription.BindFlags &
                    D3D11_BIND_RENDER_TARGET) != 0 &&
                viewDescription.Format == DXGI_FORMAT_R11G11B10_FLOAT &&
                viewDescription.ViewDimension ==
                    D3D11_RTV_DIMENSION_TEXTURE2D;
            if (!validTarget) {
                state.lastResult = E_INVALIDARG;
                targetRejected.fetch_add(1, std::memory_order_relaxed);
                if (!firstTargetRejectedLogged.exchange(
                        true,
                        std::memory_order_acq_rel)) {
                    logging::warn(
                        "Late GFSDK composite rejected renderer-tail target: texture={}x{}, format={}, mips={}, array={}, samples={}, bind=0x{:X}; RTV format={}, dimension={}; expected packed HDR={}x{}, format={}.",
                        textureDescription.Width,
                        textureDescription.Height,
                        static_cast<std::uint32_t>(textureDescription.Format),
                        textureDescription.MipLevels,
                        textureDescription.ArraySize,
                        textureDescription.SampleDesc.Count,
                        textureDescription.BindFlags,
                        static_cast<std::uint32_t>(viewDescription.Format),
                        static_cast<std::uint32_t>(
                            viewDescription.ViewDimension),
                        frame.perEyeWidth * 2u,
                        frame.perEyeHeight,
                        static_cast<std::uint32_t>(
                            DXGI_FORMAT_R11G11B10_FLOAT));
                }
                return;
            }

            ScopedShadowResourceObservationSuppression suppression;
            D3D11StateGuard guard(state.context.Get());
            auto* targetView = target.Get();
            state.context->OMSetRenderTargets(1, &targetView, nullptr);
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
            const std::array<ID3D11ShaderResourceView*, 4> resources{
                frame.outputs[0].Get(),
                frame.outputs[1].Get(),
                frame.inputs[0].Get(),
                frame.inputs[1].Get()
            };
            state.context->PSSetShaderResources(
                0,
                static_cast<UINT>(resources.size()),
                resources.data());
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
                .TopLeftX = 0.0F,
                .TopLeftY = 0.0F,
                .Width = static_cast<FLOAT>(textureDescription.Width),
                .Height = static_cast<FLOAT>(textureDescription.Height),
                .MinDepth = 0.0F,
                .MaxDepth = 1.0F
            };
            state.context->RSSetViewports(1, &viewport);
            state.context->SetPredication(nullptr, FALSE);
            state.context->Draw(3, 0);
            constexpr std::array<ID3D11ShaderResourceView*, 4>
                nullResources{};
            state.context->PSSetShaderResources(
                0,
                static_cast<UINT>(nullResources.size()),
                nullResources.data());
            state.lastResult = S_OK;

            const auto composite = framesComposited.fetch_add(
                                       1,
                                       std::memory_order_relaxed) +
                1;
            if (!firstDrawLogged.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                logging::info(
                    "Issued first late GFSDK HDR additive composite: epoch={}, target={}x{}, format={}, perEye={}x{}, frame={}. The retained Sunbeams pass and engine sky remain untouched.",
                    epoch,
                    textureDescription.Width,
                    textureDescription.Height,
                    static_cast<std::uint32_t>(textureDescription.Format),
                    frame.perEyeWidth,
                    frame.perEyeHeight,
                    composite);
            }
        }

        void hookWaitForStereoWork(void* coordinator) noexcept
        {
            hookInvocations.fetch_add(1, std::memory_order_relaxed);
            const auto original = originalWaitForStereoWork;
            if (original) {
                original(coordinator);
            }
            try {
                renderLateComposite();
            } catch (const std::exception& error) {
                drawFailures.fetch_add(1, std::memory_order_relaxed);
                logging::error(
                    "Late GFSDK composite contained a C++ exception: {}",
                    error.what());
            } catch (...) {
                drawFailures.fetch_add(1, std::memory_order_relaxed);
                logging::error(
                    "Late GFSDK composite contained an unknown C++ exception.");
            }
        }
    }

    bool prepareGfsdkLateComposite(ID3D11Device* device) noexcept
    {
        auto& state = runtime();
        std::scoped_lock lock(state.mutex);
        return initialize(state, device);
    }

    bool installGfsdkLateCompositeHook() noexcept
    {
        std::scoped_lock lock(installMutex);
        if (installed.load(std::memory_order_acquire)) {
            return true;
        }
        if (!REL::Module::IsVR() ||
            REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72) {
            logging::critical(
                "Late GFSDK composite hook requires Fallout4VR.exe 1.2.72.");
            return false;
        }

        try {
            const auto moduleBase = REL::Module::get().base();
            callsite = moduleBase + waitForStereoWorkCallsiteRva;
            originalTarget = moduleBase + waitForStereoWorkTargetRva;
            const auto guarded = callsite >= callsitePrefixSize &&
                runtime::matchesProcessBytes(
                    callsite - callsitePrefixSize,
                    waitCallBoundary) &&
                runtime::matchesProcessBytes(
                    originalTarget,
                    waitTargetPrologue) &&
                runtime::callTargets(callsite, originalTarget);
            if (!guarded) {
                logging::critical(
                    "FO4VR late GFSDK renderer-tail identity gate failed; no callsite was patched.");
                return false;
            }

            originalWaitForStereoWork =
                reinterpret_cast<WaitForStereoWork>(originalTarget);
            callPatch.configure(callsite, originalWaitCall);
            callPatch.markPotentiallyInstalled();
            const auto original = F4SE::GetTrampoline().write_call<5>(
                callsite,
                hookWaitForStereoWork);
            const auto captured = callPatch.captureInstalledBytes();
            if (original != originalTarget || !captured) {
                const auto restored = callPatch.rollback();
                if (!restored) {
                    logging::critical(
                        "Late GFSDK renderer-tail hook returned an unexpected target and could not be rolled back; retaining DLL residency.");
                }
                return false;
            }

            installed.store(true, std::memory_order_release);
            logging::info(
                "Installed guarded late GFSDK HDR composite hook: callsite=0x{:X}, original=0x{:X}.",
                callsite,
                originalTarget);
            return true;
        } catch (const std::exception& error) {
            const auto restored = callPatch.rollback();
            logging::critical(
                "Late GFSDK composite hook installation threw an exception (restored={}): {}",
                restored,
                error.what());
        } catch (...) {
            const auto restored = callPatch.rollback();
            logging::critical(
                "Late GFSDK composite hook installation threw an unknown exception (restored={}).",
                restored);
        }
        return false;
    }

    bool ownsGfsdkLateCompositeHook() noexcept
    {
        std::scoped_lock lock(installMutex);
        return callPatch.ownsCode();
    }

    GfsdkLateCompositeSnapshot gfsdkLateCompositeSnapshot() noexcept
    {
        auto& state = runtime();
        std::scoped_lock stateLock(state.mutex);
        std::scoped_lock installLock(installMutex);
        return {
            .installed = installed.load(std::memory_order_acquire),
            .callOwned = callPatch.ownsCode(),
            .initialized = state.initialized,
            .initializationFailed = state.initializationFailed,
            .callsite = callsite,
            .originalTarget = originalTarget,
            .hookInvocations = hookInvocations.load(
                std::memory_order_relaxed),
            .frameAttempts = frameAttempts.load(std::memory_order_relaxed),
            .framesComposited = framesComposited.load(
                std::memory_order_relaxed),
            .frameUnavailable = frameUnavailable.load(
                std::memory_order_relaxed),
            .targetUnavailable = targetUnavailable.load(
                std::memory_order_relaxed),
            .targetRejected = targetRejected.load(
                std::memory_order_relaxed),
            .drawFailures = drawFailures.load(std::memory_order_relaxed),
            .targetWidth = state.targetWidth,
            .targetHeight = state.targetHeight,
            .targetFormat = static_cast<std::uint32_t>(state.targetFormat),
            .lastResult = state.lastResult
        };
    }
}
