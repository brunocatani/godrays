#include "PCH.h"

#include "render/GfsdkResourceProbe.h"

#include "render/GfsdkDescriptors.h"
#include "render/HdrPackedPixelModel.h"
#include "render/ShadowResourceDiagnostic.h"
#include "render/SunbeamsStereoFix.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <d3d11_1.h>
#include <wrl/client.h>

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstdint>
#include <limits>

namespace godrays::render
{
    namespace
    {
        constexpr float probeDistanceScale = 1.0F;
        constexpr std::uint32_t probeTechnique = 0u;
        constexpr std::uint32_t probeBufferSize = 1u;
        constexpr bool probeEnable = true;
        constexpr std::uint32_t probeQuality = 1u;
        constexpr std::uint32_t readbackGridWidth = 32u;
        constexpr std::uint32_t readbackGridHeight = 32u;
        constexpr std::uint32_t readbackSampleCount =
            readbackGridWidth * readbackGridHeight;
        constexpr std::uint32_t readbackAttemptLimit = 120u;
        constexpr std::uint32_t visibleViewerInvalid = 1u << 0;
        constexpr std::uint32_t visibleMediumInvalid = 1u << 1;
        constexpr std::uint32_t visibleLightInvalid = 1u << 2;
        constexpr std::uint32_t visiblePassInvalid = 1u << 3;
        constexpr std::uint32_t visibleDimensionsUnavailable = 1u << 4;
        constexpr std::uint32_t visibleWidthMismatch = 1u << 5;
        constexpr std::uint32_t visibleHeightMismatch = 1u << 6;
        constexpr std::uint64_t readbackHashOffset =
            14695981039346656037ull;
        constexpr std::uint64_t readbackHashPrime = 1099511628211ull;
        std::atomic<ID3D11DeviceContext*> visibleOutputActiveContext{};

        struct OwnedEyeResources
        {
            Microsoft::WRL::ComPtr<ID3D11Texture2D> colorTexture;
            Microsoft::WRL::ComPtr<ID3D11RenderTargetView> colorTarget;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> colorSource;
            Microsoft::WRL::ComPtr<ID3D11Texture2D> inputTexture;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> inputSource;
            Microsoft::WRL::ComPtr<ID3D11Texture2D> inputReadbackTexture;
            Microsoft::WRL::ComPtr<ID3D11Texture2D> readbackTexture;
            Microsoft::WRL::ComPtr<ID3D11Texture2D> depthTexture;
            Microsoft::WRL::ComPtr<ID3D11DepthStencilView> depthTarget;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> depthSource;

            void reset() noexcept
            {
                readbackTexture.Reset();
                inputReadbackTexture.Reset();
                depthSource.Reset();
                depthTarget.Reset();
                depthTexture.Reset();
                inputSource.Reset();
                inputTexture.Reset();
                colorSource.Reset();
                colorTarget.Reset();
                colorTexture.Reset();
            }
        };

        struct DFLightSceneTargetResources
        {
            Microsoft::WRL::ComPtr<ID3D11Texture2D> readbackTexture;

            void reset() noexcept
            {
                readbackTexture.Reset();
            }
        };

        struct ResourceProbeState
        {
            ~ResourceProbeState() noexcept;

            std::mutex mutex;
            GfsdkLibrary library;
            GfsdkViewerDescPair viewers;
            GfsdkMediumDescAssembly medium;
            GfsdkShadowMapDescAssembly shadowMap;
            GfsdkLightDescAssembly light;
            GfsdkDirectionalPassAssembly pass;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shadowSource;
            std::array<void*, 2> contexts{};
            std::array<OwnedEyeResources, 2> resources{};
            std::array<DFLightSceneTargetResources, 2>
                dflightSceneTargetResources{};
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> immediateContext;
            Microsoft::WRL::ComPtr<ID3D11DeviceContext1> context1;
            Microsoft::WRL::ComPtr<ID3DDeviceContextState>
                isolatedContextState;
            GfsdkResourceProbeSnapshot snapshot{};
            std::array<
                std::array<std::uint32_t, readbackSampleCount>,
                2> sampledPixels{};
            std::array<
                std::array<std::uint32_t, readbackSampleCount>,
                2> inputSampledPixels{};
            std::array<
                std::array<std::uint32_t, readbackSampleCount>,
                2> dflightSceneTargetSampledPixels{};
            std::atomic_bool dflightSceneCaptureTerminal{};
            std::atomic_uint64_t dflightSceneDrawCompletions{};
            std::atomic_bool sceneInputArmed{};
            std::atomic_uint64_t visibleCompositionFrameEpoch{};
            Microsoft::WRL::ComPtr<IUnknown>
                visibleCompositionInputOwner;
            std::atomic<IUnknown*> visibleCompositionInput{};
            std::atomic_uint64_t visibleOwnershipChecks{};
            std::atomic_uint64_t visibleOwnershipMatches{};
            std::atomic_uint64_t visibleOwnershipEpochMismatches{};
            std::atomic_uint64_t visibleOwnershipInputsUnavailable{};
            std::atomic_uint64_t visibleOwnershipInputMismatches{};
            std::atomic_uintptr_t visibleOwnershipExpectedInput{};
            std::atomic_uintptr_t visibleOwnershipActualInput{};
            std::array<std::atomic<ID3D11ShaderResourceView*>, 2>
                visibleOutputSources{};
            std::array<std::atomic<ID3D11ShaderResourceView*>, 2>
                visibleInputSources{};
            std::atomic_uint64_t visibleOutputBindingAttempts{};
            std::atomic_uint64_t visibleOutputBindings{};
            std::atomic_uint64_t visibleOutputBindingFailures{};
            std::atomic_uint64_t rendererLockContentions{};
            std::atomic_bool visibleFollowupReportQueued{};
            std::atomic_bool visibleFollowupReportCompleted{};
            std::atomic_uint64_t visibleFollowupReportQueueFailures{};
            bool activePrepared{};
            bool volumeInputsReady{};
            bool readbackPending{};
            bool dflightSceneReadbackPending{};
        };

        class ScopedContextState final
        {
        public:
            ScopedContextState(
                ID3D11DeviceContext1* context,
                Microsoft::WRL::ComPtr<ID3DDeviceContextState>& isolated) noexcept :
                context_(context),
                isolated_(isolated)
            {
                if (context_ && isolated_) {
                    context_->SwapDeviceContextState(
                        isolated_.Get(),
                        previous_.GetAddressOf());
                    active_ = previous_ != nullptr;
                }
            }

            ~ScopedContextState() noexcept
            {
                if (!active_ || !context_ || !previous_) {
                    return;
                }
                Microsoft::WRL::ComPtr<ID3DDeviceContextState> probeState;
                context_->SwapDeviceContextState(
                    previous_.Get(),
                    probeState.GetAddressOf());
                if (probeState) {
                    isolated_ = std::move(probeState);
                }
            }

            ScopedContextState(const ScopedContextState&) = delete;
            ScopedContextState& operator=(const ScopedContextState&) = delete;

            [[nodiscard]] bool active() const noexcept
            {
                return active_;
            }

        private:
            ID3D11DeviceContext1* context_{};
            Microsoft::WRL::ComPtr<ID3DDeviceContextState>& isolated_;
            Microsoft::WRL::ComPtr<ID3DDeviceContextState> previous_;
            bool active_{};
        };

        [[nodiscard]] ResourceProbeState& resourceProbeState() noexcept
        {
            static ResourceProbeState value;
            return value;
        }

        void closeContextsReverse(
            ResourceProbeState& state,
            bool publishStatus) noexcept
        {
            const auto& api = state.library.api();
            auto* const first = state.contexts[0];
            auto* const second = state.contexts[1];
            if (second && api.close) {
                const auto status = api.close(second);
                if (publishStatus) {
                    state.snapshot.closeStatus[1] = status;
                }
            }
            if (first && first != second && api.close) {
                const auto status = api.close(first);
                if (publishStatus) {
                    state.snapshot.closeStatus[0] = status;
                }
            } else if (publishStatus && first && first == second) {
                state.snapshot.closeStatus[0] =
                    state.snapshot.closeStatus[1];
            }
            state.contexts = {};
        }

        void releaseGfsdkExecutionState(
            ResourceProbeState& state,
            bool publishCloseStatus) noexcept
        {
            state.sceneInputArmed.store(false, std::memory_order_release);
            // GFSDK owns device-local resources through each opaque context.
            // Close both contexts in reverse-open order before input resource
            // release and before unloading the verified library.
            closeContextsReverse(state, publishCloseStatus);
            state.shadowSource.Reset();
            state.isolatedContextState.Reset();
            state.context1.Reset();
            state.library.reset();
            state.activePrepared = false;
            state.volumeInputsReady = false;
        }

        void releasePreparedState(
            ResourceProbeState& state,
            bool publishCloseStatus) noexcept
        {
            releaseGfsdkExecutionState(state, publishCloseStatus);
            state.visibleCompositionFrameEpoch.store(
                0,
                std::memory_order_release);
            state.visibleCompositionInput.store(
                nullptr,
                std::memory_order_release);
            for (auto& source : state.visibleOutputSources) {
                source.store(nullptr, std::memory_order_release);
            }
            for (auto& source : state.visibleInputSources) {
                source.store(nullptr, std::memory_order_release);
            }
            auto* expectedContext = state.immediateContext.Get();
            (void)visibleOutputActiveContext.compare_exchange_strong(
                expectedContext,
                nullptr,
                std::memory_order_acq_rel,
                std::memory_order_relaxed);
            for (auto& resources : state.resources) {
                resources.reset();
            }
            state.immediateContext.Reset();
            state.sampledPixels = {};
            state.inputSampledPixels = {};
            for (auto& resources : state.dflightSceneTargetResources) {
                resources.reset();
            }
            state.dflightSceneTargetSampledPixels = {};
            state.dflightSceneCaptureTerminal.store(
                false,
                std::memory_order_release);
            state.dflightSceneReadbackPending = false;
            state.readbackPending = false;
            state.visibleCompositionInputOwner.Reset();
        }

        ResourceProbeState::~ResourceProbeState() noexcept
        {
            releasePreparedState(*this, false);
        }

        [[nodiscard]] HRESULT createEyeResources(
            ID3D11Device* device,
            const GfsdkViewerDesc& viewer,
            OwnedEyeResources& output) noexcept
        {
            D3D11_TEXTURE2D_DESC colorDescription{};
            colorDescription.Width = viewer.viewportWidth;
            colorDescription.Height = viewer.viewportHeight;
            colorDescription.MipLevels = 1;
            colorDescription.ArraySize = 1;
            colorDescription.Format = DXGI_FORMAT_R11G11B10_FLOAT;
            colorDescription.SampleDesc = { 1, 0 };
            colorDescription.Usage = D3D11_USAGE_DEFAULT;
            colorDescription.BindFlags =
                D3D11_BIND_RENDER_TARGET | D3D11_BIND_SHADER_RESOURCE;

            auto result = device->CreateTexture2D(
                &colorDescription,
                nullptr,
                output.colorTexture.GetAddressOf());
            if (FAILED(result)) {
                return result;
            }
            result = device->CreateRenderTargetView(
                output.colorTexture.Get(),
                nullptr,
                output.colorTarget.GetAddressOf());
            if (FAILED(result)) {
                return result;
            }
            result = device->CreateShaderResourceView(
                output.colorTexture.Get(),
                nullptr,
                output.colorSource.GetAddressOf());
            if (FAILED(result)) {
                return result;
            }
            result = device->CreateTexture2D(
                &colorDescription,
                nullptr,
                output.inputTexture.GetAddressOf());
            if (FAILED(result)) {
                return result;
            }
            result = device->CreateShaderResourceView(
                output.inputTexture.Get(),
                nullptr,
                output.inputSource.GetAddressOf());
            if (FAILED(result)) {
                return result;
            }

            auto readbackDescription = colorDescription;
            readbackDescription.Usage = D3D11_USAGE_STAGING;
            readbackDescription.BindFlags = 0;
            readbackDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            readbackDescription.MiscFlags = 0;
            result = device->CreateTexture2D(
                &readbackDescription,
                nullptr,
                output.inputReadbackTexture.GetAddressOf());
            if (FAILED(result)) {
                return result;
            }
            result = device->CreateTexture2D(
                &readbackDescription,
                nullptr,
                output.readbackTexture.GetAddressOf());
            if (FAILED(result)) {
                return result;
            }

            D3D11_TEXTURE2D_DESC depthDescription{};
            depthDescription.Width = viewer.viewportWidth;
            depthDescription.Height = viewer.viewportHeight;
            depthDescription.MipLevels = 1;
            depthDescription.ArraySize = 1;
            depthDescription.Format = DXGI_FORMAT_R24G8_TYPELESS;
            depthDescription.SampleDesc = { 1, 0 };
            depthDescription.Usage = D3D11_USAGE_DEFAULT;
            depthDescription.BindFlags =
                D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            result = device->CreateTexture2D(
                &depthDescription,
                nullptr,
                output.depthTexture.GetAddressOf());
            if (FAILED(result)) {
                return result;
            }

            D3D11_DEPTH_STENCIL_VIEW_DESC depthTargetDescription{};
            depthTargetDescription.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
            depthTargetDescription.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
            depthTargetDescription.Texture2D.MipSlice = 0;
            result = device->CreateDepthStencilView(
                output.depthTexture.Get(),
                &depthTargetDescription,
                output.depthTarget.GetAddressOf());
            if (FAILED(result)) {
                return result;
            }

            D3D11_SHADER_RESOURCE_VIEW_DESC depthSourceDescription{};
            depthSourceDescription.Format = DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            depthSourceDescription.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
            depthSourceDescription.Texture2D.MostDetailedMip = 0;
            depthSourceDescription.Texture2D.MipLevels = 1;
            return device->CreateShaderResourceView(
                output.depthTexture.Get(),
                &depthSourceDescription,
                output.depthSource.GetAddressOf());
        }

        void captureInternalDepth(
            ID3D11DepthStencilView* internalDepth,
            GfsdkResourceProbeEyeSnapshot& output) noexcept
        {
            output.internalDepthView = reinterpret_cast<std::uintptr_t>(
                internalDepth);
            if (!internalDepth) {
                return;
            }

            D3D11_DEPTH_STENCIL_VIEW_DESC depthViewDescription{};
            internalDepth->GetDesc(&depthViewDescription);
            output.depthViewFormat = depthViewDescription.Format;
            output.depthViewDimension = depthViewDescription.ViewDimension;

            // GetInternalDepth returns a borrowed DSV in this exact DLL. Do
            // not Attach, AddRef, Release, or retain it. GetResource performs
            // its own AddRef, so only that returned resource is owned here.
            ID3D11Resource* rawResource{};
            internalDepth->GetResource(&rawResource);
            Microsoft::WRL::ComPtr<ID3D11Resource> resource;
            resource.Attach(rawResource);
            output.internalDepthResource = reinterpret_cast<std::uintptr_t>(
                rawResource);
            if (!resource) {
                return;
            }

            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            if (FAILED(resource.As(&texture)) || !texture) {
                return;
            }
            D3D11_TEXTURE2D_DESC description{};
            texture->GetDesc(&description);
            output.textureWidth = description.Width;
            output.textureHeight = description.Height;
            output.textureMipLevels = description.MipLevels;
            output.textureArraySize = description.ArraySize;
            output.textureFormat = description.Format;
            output.textureBindFlags = description.BindFlags;
            output.textureSampleCount = description.SampleDesc.Count;
            const auto expectedBindFlags =
                D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            output.internalDepthValid =
                output.depthViewFormat == DXGI_FORMAT_D24_UNORM_S8_UINT &&
                output.depthViewDimension ==
                    D3D11_DSV_DIMENSION_TEXTURE2DMS &&
                output.viewerWidth > 0 &&
                output.viewerWidth % 2 == 0 &&
                description.Width == output.viewerWidth / 2 &&
                output.viewerHeight > 0 &&
                output.viewerHeight % 2 == 0 &&
                description.Height == output.viewerHeight / 2 &&
                description.MipLevels == 1 &&
                description.ArraySize == 1 &&
                description.Format == DXGI_FORMAT_R24G8_TYPELESS &&
                description.SampleDesc.Count == 1 &&
                description.BindFlags == expectedBindFlags;
        }

        [[nodiscard]] GfsdkResourceProbeStatus copySceneInputs(
            ResourceProbeState& state,
            ID3D11DeviceContext* context,
            ID3D11Texture2D* submittedColor,
            ID3D11ShaderResourceView* submittedDepth,
            std::uint64_t sceneDepthFrameEpoch,
            bool captureInputReadback) noexcept
        {
            if (!submittedColor || !submittedDepth ||
                sceneDepthFrameEpoch == 0) {
                return GfsdkResourceProbeStatus::waitingForSceneInputs;
            }

            D3D11_TEXTURE2D_DESC colorDescription{};
            submittedColor->GetDesc(&colorDescription);
            state.snapshot.sceneColorWidth = colorDescription.Width;
            state.snapshot.sceneColorHeight = colorDescription.Height;
            state.snapshot.sceneColorFormat = colorDescription.Format;
            const auto perEyeWidth = state.viewers.perEyeWidth;
            const auto perEyeHeight = state.viewers.perEyeHeight;
            if (perEyeWidth == 0 || perEyeHeight == 0 ||
                colorDescription.Width != perEyeWidth * 2u ||
                colorDescription.Height != perEyeHeight ||
                colorDescription.MipLevels != 1 ||
                colorDescription.ArraySize != 1 ||
                colorDescription.Format != DXGI_FORMAT_R11G11B10_FLOAT ||
                colorDescription.SampleDesc.Count != 1) {
                return GfsdkResourceProbeStatus::sceneColorInvalid;
            }

            ID3D11Resource* rawDepthResource{};
            submittedDepth->GetResource(&rawDepthResource);
            Microsoft::WRL::ComPtr<ID3D11Resource> depthResource;
            depthResource.Attach(rawDepthResource);
            Microsoft::WRL::ComPtr<ID3D11Texture2D> depthTexture;
            if (!depthResource || FAILED(depthResource.As(&depthTexture)) ||
                !depthTexture) {
                return GfsdkResourceProbeStatus::sceneDepthInvalid;
            }
            D3D11_TEXTURE2D_DESC depthDescription{};
            depthTexture->GetDesc(&depthDescription);
            state.snapshot.sceneDepthWidth = depthDescription.Width;
            state.snapshot.sceneDepthHeight = depthDescription.Height;
            state.snapshot.sceneDepthFormat = depthDescription.Format;
            if (depthDescription.Width != colorDescription.Width ||
                depthDescription.Height != colorDescription.Height ||
                depthDescription.MipLevels != 1 ||
                depthDescription.ArraySize != 1 ||
                depthDescription.Format != DXGI_FORMAT_R24G8_TYPELESS ||
                depthDescription.SampleDesc.Count != 1) {
                return GfsdkResourceProbeStatus::sceneDepthInvalid;
            }

            for (std::size_t eye = 0; eye < state.resources.size(); ++eye) {
                const auto left = static_cast<UINT>(eye) * perEyeWidth;
                const D3D11_BOX eyeRegion{
                    .left = left,
                    .top = 0,
                    .front = 0,
                    .right = left + perEyeWidth,
                    .bottom = perEyeHeight,
                    .back = 1
                };
                auto& resources = state.resources[eye];
                context->CopySubresourceRegion(
                    resources.inputTexture.Get(),
                    0,
                    0,
                    0,
                    0,
                    submittedColor,
                    0,
                    &eyeRegion);
                context->CopyResource(
                    resources.colorTexture.Get(),
                    resources.inputTexture.Get());
                context->CopySubresourceRegion(
                    resources.depthTexture.Get(),
                    0,
                    0,
                    0,
                    0,
                    depthTexture.Get(),
                    0,
                    &eyeRegion);
                if (captureInputReadback) {
                    context->CopyResource(
                        resources.inputReadbackTexture.Get(),
                        resources.inputTexture.Get());
                }
            }
            state.snapshot.sceneInputsCopied = true;
            state.snapshot.sceneDepthFrameEpoch = sceneDepthFrameEpoch;
            return GfsdkResourceProbeStatus::prepared;
        }

        void runEye(
            ResourceProbeState& state,
            ID3D11DeviceContext* deviceContext,
            std::size_t eyeIndex) noexcept
        {
            auto& output = state.snapshot.eyes[eyeIndex];
            const auto& resources = state.resources[eyeIndex];
            const auto& api = state.library.api();
            auto* const context = state.contexts[eyeIndex];

            output.beginStatus = gfsdkProbeCallNotIssued;
            output.getDepthStatus = gfsdkProbeCallNotIssued;
            output.renderVolumeStatus = gfsdkProbeCallNotIssued;
            output.endStatus = gfsdkProbeCallNotIssued;
            output.applyLightingStatus = gfsdkProbeCallNotIssued;
            output.internalDepthView = 0;
            output.internalDepthResource = 0;
            output.internalDepthValid = false;
            output.viewerWidth = state.viewers.eyes[eyeIndex].viewportWidth;
            output.viewerHeight = state.viewers.eyes[eyeIndex].viewportHeight;

            output.beginStatus = api.beginAccumulation(
                context,
                deviceContext,
                &state.viewers.eyes[eyeIndex],
                resources.colorTarget.Get(),
                resources.depthSource.Get(),
                &state.medium.descriptor,
                probeDistanceScale,
                probeTechnique,
                probeBufferSize,
                probeEnable,
                probeQuality);
            if (output.beginStatus == gfsdkSuccess) {
                ID3D11DepthStencilView* internalDepth{};
                output.getDepthStatus = api.getInternalDepth(
                    context,
                    &internalDepth);
                if (output.getDepthStatus == gfsdkSuccess) {
                    captureInternalDepth(internalDepth, output);
                    if (output.internalDepthValid) {
                        output.renderVolumeStatus = api.renderVolume(
                            context,
                            deviceContext,
                            &state.shadowMap.descriptor,
                            state.shadowSource.Get(),
                            &state.light.descriptor,
                            state.pass.volumeBlendFactor,
                            state.pass.targetRaySize,
                            state.pass.gridResolution,
                            state.pass.shadowBias);
                    }
                }
                output.endStatus = api.endAccumulation(
                    context,
                    deviceContext);
                if (output.renderVolumeStatus == gfsdkSuccess &&
                    output.endStatus == gfsdkSuccess) {
                    output.applyLightingStatus = api.applyLighting(
                        context,
                        deviceContext,
                        resources.colorTarget.Get(),
                        resources.depthSource.Get(),
                        &state.pass.postProcessEyes[eyeIndex],
                        state.pass.upsampleQuality,
                        state.pass.applyBlendFactor,
                        nullptr);
                }
            }
        }

        [[nodiscard]] bool acceptVisibleFrameInputs(
            ResourceProbeState& state,
            const GfsdkViewerDescPair& viewers,
            const GfsdkMediumDescAssembly& medium,
            const GfsdkLightDescAssembly& light,
            const GfsdkDirectionalPassAssembly& pass) noexcept
        {
            std::uint32_t rejectionMask{};
            rejectionMask |= viewers.valid ? 0u : visibleViewerInvalid;
            rejectionMask |= medium.valid ? 0u : visibleMediumInvalid;
            rejectionMask |= light.valid ? 0u : visibleLightInvalid;
            rejectionMask |= pass.valid ? 0u : visiblePassInvalid;
            rejectionMask |= viewers.perEyeWidth != 0 &&
                    viewers.perEyeHeight != 0 ?
                0u : visibleDimensionsUnavailable;
            rejectionMask |=
                viewers.perEyeWidth == state.viewers.perEyeWidth ?
                0u : visibleWidthMismatch;
            rejectionMask |=
                viewers.perEyeHeight == state.viewers.perEyeHeight ?
                0u : visibleHeightMismatch;
            if (rejectionMask != 0) {
                ++state.snapshot.visibleInputRejects;
                state.snapshot.visibleLastInputRejectMask = rejectionMask;
                state.snapshot.visibleLastViewerStatus =
                    static_cast<std::uint32_t>(viewers.status);
                state.snapshot.visibleLastMediumStatus =
                    static_cast<std::uint32_t>(medium.status);
                state.snapshot.visibleLastLightStatus =
                    static_cast<std::uint32_t>(light.status);
                state.snapshot.visibleLastPassStatus =
                    static_cast<std::uint32_t>(pass.status);
                state.snapshot.visibleLastPerEyeWidth = viewers.perEyeWidth;
                state.snapshot.visibleLastPerEyeHeight =
                    viewers.perEyeHeight;
                return false;
            }
            state.viewers = viewers;
            state.medium = medium;
            state.light = light;
            state.pass = pass;
            return true;
        }

        [[nodiscard]] bool publishVisibleOutputs(
            ResourceProbeState& state,
            ID3D11Texture2D* packedInput) noexcept
        {
            if (!packedInput) {
                return false;
            }
            D3D11_TEXTURE2D_DESC outputDescription{};
            packedInput->GetDesc(&outputDescription);
            const auto perEyeWidth = state.viewers.perEyeWidth;
            const auto perEyeHeight = state.viewers.perEyeHeight;
            if (perEyeWidth == 0 || perEyeHeight == 0 ||
                outputDescription.Width != perEyeWidth * 2u ||
                outputDescription.Height != perEyeHeight ||
                outputDescription.MipLevels != 1 ||
                outputDescription.ArraySize != 1 ||
                outputDescription.Format != DXGI_FORMAT_R11G11B10_FLOAT ||
                outputDescription.SampleDesc.Count != 1) {
                return false;
            }

            Microsoft::WRL::ComPtr<IUnknown> inputIdentity;
            if (FAILED(packedInput->QueryInterface(
                    IID_PPV_ARGS(inputIdentity.GetAddressOf()))) ||
                !inputIdentity) {
                return false;
            }
            Microsoft::WRL::ComPtr<IUnknown> previousOwner =
                std::move(state.visibleCompositionInputOwner);
            state.visibleCompositionInputOwner = inputIdentity;
            state.visibleCompositionInput.store(
                inputIdentity.Get(),
                std::memory_order_release);
            return true;
        }

        void sampleReadback(
            const D3D11_MAPPED_SUBRESOURCE& mapped,
            std::uint32_t width,
            std::uint32_t height,
            GfsdkResourceProbeEyeSnapshot& output,
            std::array<std::uint32_t, readbackSampleCount>& samples) noexcept
        {
            output.sampledPixels = 0;
            output.nonZeroSamples = 0;
            output.nonBlackSamples = 0;
            output.sampleHash = 0;
            output.minimumChannels.fill(
                (std::numeric_limits<float>::max)());
            output.maximumChannels.fill(0.0F);
            std::array<double, 3> channelSums{};
            auto hash = readbackHashOffset;
            std::uint32_t sampleIndex{};
            for (std::uint32_t gridY = 0; gridY < readbackGridHeight;
                 ++gridY) {
                const auto y = static_cast<std::uint32_t>(
                    (static_cast<std::uint64_t>(gridY * 2u + 1u) * height) /
                    (readbackGridHeight * 2u));
                const auto* const row =
                    static_cast<const std::uint8_t*>(mapped.pData) +
                    static_cast<std::size_t>(y) * mapped.RowPitch;
                for (std::uint32_t gridX = 0; gridX < readbackGridWidth;
                     ++gridX) {
                    const auto x = static_cast<std::uint32_t>(
                        (static_cast<std::uint64_t>(gridX * 2u + 1u) *
                            width) /
                        (readbackGridWidth * 2u));
                    const auto* const pixel = row +
                        static_cast<std::size_t>(x) * 4u;
                    const auto packed =
                        static_cast<std::uint32_t>(pixel[0]) |
                        (static_cast<std::uint32_t>(pixel[1]) << 8u) |
                        (static_cast<std::uint32_t>(pixel[2]) << 16u) |
                        (static_cast<std::uint32_t>(pixel[3]) << 24u);
                    samples[sampleIndex++] = packed;
                    hash ^= packed;
                    hash *= readbackHashPrime;
                    if (packed != 0) {
                        ++output.nonZeroSamples;
                    }
                    const auto decoded = decodeR11G11B10Float(packed);
                    const std::array channels{
                        decoded.red,
                        decoded.green,
                        decoded.blue
                    };
                    if (std::isfinite(decoded.red) &&
                        std::isfinite(decoded.green) &&
                        std::isfinite(decoded.blue) &&
                        std::max({
                            channels[0],
                            channels[1],
                            channels[2]
                        }) > 0.000001F) {
                        ++output.nonBlackSamples;
                    }
                    for (std::size_t channel = 0; channel < 3;
                         ++channel) {
                        if (!std::isfinite(channels[channel])) {
                            continue;
                        }
                        output.minimumChannels[channel] = std::min(
                            output.minimumChannels[channel],
                            channels[channel]);
                        output.maximumChannels[channel] = std::max(
                            output.maximumChannels[channel],
                            channels[channel]);
                        channelSums[channel] += channels[channel];
                    }
                }
            }
            output.sampledPixels = sampleIndex;
            output.sampleHash = hash;
            for (std::size_t channel = 0; channel < 3; ++channel) {
                output.meanChannels[channel] = static_cast<float>(
                    channelSums[channel] /
                    static_cast<double>(sampleIndex));
            }
        }

        [[nodiscard]] std::uint32_t sceneTargetBytesPerPixel(
            DXGI_FORMAT format) noexcept
        {
            switch (format) {
            case DXGI_FORMAT_R32G32B32A32_TYPELESS:
            case DXGI_FORMAT_R32G32B32A32_FLOAT:
            case DXGI_FORMAT_R32G32B32A32_UINT:
            case DXGI_FORMAT_R32G32B32A32_SINT:
                return 16;
            case DXGI_FORMAT_R32G32B32_TYPELESS:
            case DXGI_FORMAT_R32G32B32_FLOAT:
            case DXGI_FORMAT_R32G32B32_UINT:
            case DXGI_FORMAT_R32G32B32_SINT:
                return 12;
            case DXGI_FORMAT_R16G16B16A16_TYPELESS:
            case DXGI_FORMAT_R16G16B16A16_FLOAT:
            case DXGI_FORMAT_R16G16B16A16_UNORM:
            case DXGI_FORMAT_R16G16B16A16_UINT:
            case DXGI_FORMAT_R16G16B16A16_SNORM:
            case DXGI_FORMAT_R16G16B16A16_SINT:
            case DXGI_FORMAT_R32G32_TYPELESS:
            case DXGI_FORMAT_R32G32_FLOAT:
            case DXGI_FORMAT_R32G32_UINT:
            case DXGI_FORMAT_R32G32_SINT:
                return 8;
            case DXGI_FORMAT_R10G10B10A2_TYPELESS:
            case DXGI_FORMAT_R10G10B10A2_UNORM:
            case DXGI_FORMAT_R10G10B10A2_UINT:
            case DXGI_FORMAT_R11G11B10_FLOAT:
            case DXGI_FORMAT_R8G8B8A8_TYPELESS:
            case DXGI_FORMAT_R8G8B8A8_UNORM:
            case DXGI_FORMAT_R8G8B8A8_UNORM_SRGB:
            case DXGI_FORMAT_R8G8B8A8_UINT:
            case DXGI_FORMAT_R8G8B8A8_SNORM:
            case DXGI_FORMAT_R8G8B8A8_SINT:
            case DXGI_FORMAT_R16G16_TYPELESS:
            case DXGI_FORMAT_R16G16_FLOAT:
            case DXGI_FORMAT_R16G16_UNORM:
            case DXGI_FORMAT_R16G16_UINT:
            case DXGI_FORMAT_R16G16_SNORM:
            case DXGI_FORMAT_R16G16_SINT:
            case DXGI_FORMAT_R32_TYPELESS:
            case DXGI_FORMAT_D32_FLOAT:
            case DXGI_FORMAT_R32_FLOAT:
            case DXGI_FORMAT_R32_UINT:
            case DXGI_FORMAT_R32_SINT:
            case DXGI_FORMAT_B8G8R8A8_UNORM:
            case DXGI_FORMAT_B8G8R8X8_UNORM:
            case DXGI_FORMAT_B8G8R8A8_TYPELESS:
            case DXGI_FORMAT_B8G8R8A8_UNORM_SRGB:
            case DXGI_FORMAT_B8G8R8X8_TYPELESS:
            case DXGI_FORMAT_B8G8R8X8_UNORM_SRGB:
                return 4;
            default:
                return 0;
            }
        }

        void sampleSceneTargetReadback(
            const D3D11_MAPPED_SUBRESOURCE& mapped,
            GfsdkSceneTargetSnapshot& output,
            std::array<std::uint32_t, readbackSampleCount>& samples) noexcept
        {
            output.sampledPixels = 0;
            output.nonZeroSamples = 0;
            output.nonBlackSamples = 0;
            output.sampleHash = 0;
            output.minimumChannels.fill(255u);
            output.maximumChannels.fill(0u);
            std::array<std::uint64_t, 4> channelSums{};
            auto hash = readbackHashOffset;
            std::uint32_t sampleIndex{};
            for (std::uint32_t gridY = 0; gridY < readbackGridHeight;
                 ++gridY) {
                const auto y = static_cast<std::uint32_t>(
                    (static_cast<std::uint64_t>(gridY * 2u + 1u) *
                        output.textureHeight) /
                    (readbackGridHeight * 2u));
                const auto* const row =
                    static_cast<const std::uint8_t*>(mapped.pData) +
                    static_cast<std::size_t>(y) * mapped.RowPitch;
                for (std::uint32_t gridX = 0; gridX < readbackGridWidth;
                     ++gridX) {
                    const auto x = static_cast<std::uint32_t>(
                        (static_cast<std::uint64_t>(gridX * 2u + 1u) *
                            output.textureWidth) /
                        (readbackGridWidth * 2u));
                    const auto* const pixel = row +
                        static_cast<std::size_t>(x) * output.bytesPerPixel;
                    const auto packed =
                        static_cast<std::uint32_t>(pixel[0]) |
                        (static_cast<std::uint32_t>(pixel[1]) << 8u) |
                        (static_cast<std::uint32_t>(pixel[2]) << 16u) |
                        (static_cast<std::uint32_t>(pixel[3]) << 24u);
                    samples[sampleIndex++] = packed;
                    hash ^= packed;
                    hash *= readbackHashPrime;
                    if (packed != 0) {
                        ++output.nonZeroSamples;
                    }
                    if (pixel[0] != 0 || pixel[1] != 0 || pixel[2] != 0) {
                        ++output.nonBlackSamples;
                    }
                    for (std::size_t channel = 0; channel < 4; ++channel) {
                        output.minimumChannels[channel] = std::min(
                            output.minimumChannels[channel],
                            pixel[channel]);
                        output.maximumChannels[channel] = std::max(
                            output.maximumChannels[channel],
                            pixel[channel]);
                        channelSums[channel] += pixel[channel];
                    }
                }
            }
            output.sampledPixels = sampleIndex;
            output.sampleHash = hash;
            for (std::size_t channel = 0; channel < 4; ++channel) {
                output.meanChannels[channel] = static_cast<float>(
                    static_cast<double>(channelSums[channel]) /
                    static_cast<double>(sampleIndex));
            }
        }

        [[nodiscard]] bool finishDFLightSceneTargetReadback(
            ResourceProbeState& state,
            ID3D11DeviceContext* context) noexcept
        {
            if (!state.dflightSceneReadbackPending) {
                return true;
            }
            ++state.snapshot.dflightSceneCaptureAttempts;
            bool allMapped = true;
            for (std::size_t targetIndex = 0;
                 targetIndex < state.snapshot.dflightSceneTargetCount;
                 ++targetIndex) {
                auto& output = state.snapshot.dflightSceneTargets[targetIndex];
                D3D11_MAPPED_SUBRESOURCE mapped{};
                output.readbackMapStatus = context->Map(
                    state.dflightSceneTargetResources[targetIndex]
                        .readbackTexture.Get(),
                    0,
                    D3D11_MAP_READ,
                    D3D11_MAP_FLAG_DO_NOT_WAIT,
                    &mapped);
                if (output.readbackMapStatus ==
                    DXGI_ERROR_WAS_STILL_DRAWING) {
                    allMapped = false;
                    continue;
                }
                if (FAILED(output.readbackMapStatus) || !mapped.pData ||
                    mapped.RowPitch <
                        output.textureWidth * output.bytesPerPixel) {
                    if (SUCCEEDED(output.readbackMapStatus)) {
                        context->Unmap(
                            state.dflightSceneTargetResources[targetIndex]
                                .readbackTexture.Get(),
                            0);
                        output.readbackMapStatus = E_FAIL;
                    }
                    state.dflightSceneReadbackPending = false;
                    return true;
                }
                sampleSceneTargetReadback(
                    mapped,
                    output,
                    state.dflightSceneTargetSampledPixels[targetIndex]);
                context->Unmap(
                    state.dflightSceneTargetResources[targetIndex]
                        .readbackTexture.Get(),
                    0);
                output.readbackCompleted = true;
            }
            if (!allMapped) {
                if (state.snapshot.dflightSceneCaptureAttempts <
                    readbackAttemptLimit) {
                    return false;
                }
                state.dflightSceneReadbackPending = false;
                return true;
            }
            state.snapshot.dflightSceneCaptureCompleted = true;
            state.dflightSceneReadbackPending = false;
            return true;
        }

        [[nodiscard]] GfsdkResourceProbeStatus readbackStatus(
            GfsdkResourceProbeSnapshot& snapshot,
            const std::array<
                std::array<std::uint32_t, readbackSampleCount>,
                2>& inputSamples,
            const std::array<
                std::array<std::uint32_t, readbackSampleCount>,
                2>& outputSamples) noexcept
        {
            if (snapshot.eyes[0].nonBlackSamples == 0) {
                return GfsdkResourceProbeStatus::firstOutputEmpty;
            }
            if (snapshot.eyes[1].nonBlackSamples == 0) {
                return GfsdkResourceProbeStatus::secondOutputEmpty;
            }

            for (std::size_t eye = 0; eye < snapshot.eyes.size(); ++eye) {
                auto& output = snapshot.eyes[eye];
                output.changedSamples = 0;
                output.maximumInputOutputChannelDelta = 0.0F;
                double absoluteDeltaSum{};
                for (std::size_t index = 0; index < readbackSampleCount;
                     ++index) {
                    const auto input = inputSamples[eye][index];
                    const auto result = outputSamples[eye][index];
                    if (input != result) {
                        ++output.changedSamples;
                    }
                    for (const auto delta :
                         absoluteHdrDifference(input, result)) {
                        output.maximumInputOutputChannelDelta = std::max(
                            output.maximumInputOutputChannelDelta,
                            delta);
                        absoluteDeltaSum += delta;
                    }
                }
                output.meanAbsoluteInputOutputDelta = static_cast<float>(
                    absoluteDeltaSum /
                    static_cast<double>(readbackSampleCount * 3u));
                if (output.changedSamples == 0) {
                    return eye == 0 ?
                        GfsdkResourceProbeStatus::firstOutputUnchanged :
                        GfsdkResourceProbeStatus::secondOutputUnchanged;
                }
            }

            snapshot.differingSamples = 0;
            snapshot.maximumChannelDelta = 0.0F;
            for (std::size_t index = 0; index < readbackSampleCount;
                 ++index) {
                const auto first = outputSamples[0][index];
                const auto second = outputSamples[1][index];
                if (first != second) {
                    ++snapshot.differingSamples;
                }
                for (const auto delta :
                     absoluteHdrDifference(first, second)) {
                    snapshot.maximumChannelDelta = std::max(
                        snapshot.maximumChannelDelta,
                        delta);
                }
            }
            if (snapshot.differingSamples == 0) {
                return GfsdkResourceProbeStatus::outputSamplesIdentical;
            }
            return GfsdkResourceProbeStatus::succeeded;
        }

        [[nodiscard]] GfsdkResourceProbeStatus completedStatus(
            const GfsdkResourceProbeSnapshot& snapshot) noexcept
        {
            const auto& first = snapshot.eyes[0];
            const auto& second = snapshot.eyes[1];
            if (first.beginStatus != gfsdkSuccess) {
                return GfsdkResourceProbeStatus::firstBeginFailed;
            }
            if (first.getDepthStatus != gfsdkSuccess ||
                first.internalDepthView == 0) {
                return GfsdkResourceProbeStatus::firstDepthFailed;
            }
            if (!first.internalDepthValid) {
                return GfsdkResourceProbeStatus::internalDepthInvalid;
            }
            if (first.renderVolumeStatus != gfsdkSuccess) {
                return GfsdkResourceProbeStatus::firstVolumeFailed;
            }
            if (first.endStatus != gfsdkSuccess) {
                return GfsdkResourceProbeStatus::firstEndFailed;
            }
            if (first.applyLightingStatus != gfsdkSuccess) {
                return GfsdkResourceProbeStatus::firstApplyFailed;
            }
            if (second.beginStatus != gfsdkSuccess) {
                return GfsdkResourceProbeStatus::secondBeginFailed;
            }
            if (second.getDepthStatus != gfsdkSuccess ||
                second.internalDepthView == 0) {
                return GfsdkResourceProbeStatus::secondDepthFailed;
            }
            if (!second.internalDepthValid) {
                return GfsdkResourceProbeStatus::internalDepthInvalid;
            }
            if (second.renderVolumeStatus != gfsdkSuccess) {
                return GfsdkResourceProbeStatus::secondVolumeFailed;
            }
            if (second.endStatus != gfsdkSuccess) {
                return GfsdkResourceProbeStatus::secondEndFailed;
            }
            if (second.applyLightingStatus != gfsdkSuccess) {
                return GfsdkResourceProbeStatus::secondApplyFailed;
            }
            if (first.internalDepthView == second.internalDepthView ||
                first.internalDepthResource == second.internalDepthResource) {
                return GfsdkResourceProbeStatus::internalDepthAliased;
            }
            if (first.textureWidth != second.textureWidth ||
                first.textureHeight != second.textureHeight ||
                first.textureFormat != second.textureFormat ||
                first.depthViewFormat != second.depthViewFormat) {
                return GfsdkResourceProbeStatus::internalDepthInvalid;
            }
            return GfsdkResourceProbeStatus::succeeded;
        }

        DWORD WINAPI reportResourceProbe(void*) noexcept
        {
            GfsdkResourceProbeSnapshot snapshot;
            {
                auto& state = resourceProbeState();
                std::scoped_lock lock(state.mutex);
                state.snapshot.reportCompleted = true;
                snapshot = state.snapshot;
            }
            logging::info(
                "GFSDK dual-context offscreen lighting qualification: staged={}, volumeStaged={}, prepared={}, attempted={}, completed={}, succeeded={}, status={}, library=[status={},version=0x{:08X}/{}], isolation=[ready={},result=0x{:08X}], open=[{},{}], closeReverse=[{},{}], resourceResult=0x{:08X}, shadow=0x{:X}, scene=[copied={},epoch={},color={}x{}/fmt{},depth={}x{}/fmt{}], RenderVolume=[blend={},targetRaySize={},gridResolution={},bias={}], ApplyLighting=[upsampleQuality={},blend={},blendState=null], readback=[issued={},completed={},attempts={},differingSamples={},maximumChannelDelta={}], report=[queued={},completed={},failures={}]. Qualification completed on plugin-owned eye targets; any later visible transition is reported separately.",
                snapshot.staged,
                snapshot.volumeStaged,
                snapshot.prepared,
                snapshot.attempted,
                snapshot.completed,
                snapshot.succeeded,
                gfsdkResourceProbeStatusName(snapshot.status),
                gfsdkLibraryStatusName(snapshot.libraryStatus),
                snapshot.libraryVersion,
                snapshot.libraryVersionStatus,
                snapshot.stateIsolationReady,
                static_cast<std::uint32_t>(snapshot.stateIsolationResult),
                snapshot.openStatus[0],
                snapshot.openStatus[1],
                snapshot.closeStatus[1],
                snapshot.closeStatus[0],
                static_cast<std::uint32_t>(snapshot.resourceCreationResult),
                snapshot.shadowSource,
                snapshot.sceneInputsCopied,
                snapshot.sceneDepthFrameEpoch,
                snapshot.sceneColorWidth,
                snapshot.sceneColorHeight,
                snapshot.sceneColorFormat,
                snapshot.sceneDepthWidth,
                snapshot.sceneDepthHeight,
                snapshot.sceneDepthFormat,
                snapshot.volumeBlendFactor,
                snapshot.targetRaySize,
                snapshot.gridResolution,
                snapshot.shadowBias,
                snapshot.upsampleQuality,
                snapshot.applyBlendFactor,
                snapshot.readbackIssued,
                snapshot.readbackCompleted,
                snapshot.readbackAttempts,
                snapshot.differingSamples,
                snapshot.maximumChannelDelta,
                snapshot.reportQueued,
                snapshot.reportCompleted,
                snapshot.reportQueueFailures);
            logging::info(
                "DFLight scene-target capture: attempted={}, issued={}, completed={}, qualifiedDrawCompletions={}, drawMethod={}, mapAttempts={}, targets={}.",
                snapshot.dflightSceneCaptureAttempted,
                snapshot.dflightSceneCaptureIssued,
                snapshot.dflightSceneCaptureCompleted,
                snapshot.dflightSceneDrawCompletions,
                snapshot.dflightSceneDrawMethod,
                snapshot.dflightSceneCaptureAttempts,
                snapshot.dflightSceneTargetCount);
            for (std::size_t targetIndex = 0;
                 targetIndex < snapshot.dflightSceneTargetCount;
                 ++targetIndex) {
                const auto& value =
                    snapshot.dflightSceneTargets[targetIndex];
                logging::info(
                    "DFLight scene target {}: captured={}, readback={}, context=0x{:X}, RTV=0x{:X}, resource=0x{:X}, create=0x{:08X}, map=0x{:08X}, view=[format={},dimension={}], texture=[{}x{},mips={},array={},format={},bind=0x{:X},samples={},bytesPerPixel={}], pixels=[sampled={},hash=0x{:016X},nonZero={},nonBlack={},min=[{},{},{},{}],max=[{},{},{},{}],mean=[{},{},{},{}]].",
                    value.renderTargetIndex,
                    value.captured,
                    value.readbackCompleted,
                    value.context,
                    value.renderTargetView,
                    value.resource,
                    static_cast<std::uint32_t>(
                        value.resourceCreationResult),
                    static_cast<std::uint32_t>(value.readbackMapStatus),
                    value.viewFormat,
                    value.viewDimension,
                    value.textureWidth,
                    value.textureHeight,
                    value.textureMipLevels,
                    value.textureArraySize,
                    value.textureFormat,
                    value.textureBindFlags,
                    value.textureSampleCount,
                    value.bytesPerPixel,
                    value.sampledPixels,
                    value.sampleHash,
                    value.nonZeroSamples,
                    value.nonBlackSamples,
                    value.minimumChannels[0],
                    value.minimumChannels[1],
                    value.minimumChannels[2],
                    value.minimumChannels[3],
                    value.maximumChannels[0],
                    value.maximumChannels[1],
                    value.maximumChannels[2],
                    value.maximumChannels[3],
                    value.meanChannels[0],
                    value.meanChannels[1],
                    value.meanChannels[2],
                    value.meanChannels[3]);
            }
            for (std::size_t eye = 0; eye < snapshot.eyes.size(); ++eye) {
                const auto& value = snapshot.eyes[eye];
                logging::info(
                    "GFSDK offscreen lighting eye {}: calls=[Begin={},GetDepth={},RenderVolume={},End={},ApplyLighting={},InputMap={},OutputMap={}], context=0x{:X}, borrowedDSV=0x{:X}, resource=0x{:X}, valid={}, viewer={}x{}, DSV=[format={},dimension={}], texture=[{}x{},mips={},array={},format={},bind=0x{:X},samples={}], HDR pixels=[sampled={},inputHash=0x{:016X},outputHash=0x{:016X},changed={},maxDelta={},meanAbsoluteDelta={},nonZero={},nonBlack={},min=[{},{},{}],max=[{},{},{}],mean=[{},{},{}]].",
                    eye,
                    value.beginStatus,
                    value.getDepthStatus,
                    value.renderVolumeStatus,
                    value.endStatus,
                    value.applyLightingStatus,
                    value.inputReadbackMapStatus,
                    value.readbackMapStatus,
                    value.context,
                    value.internalDepthView,
                    value.internalDepthResource,
                    value.internalDepthValid,
                    value.viewerWidth,
                    value.viewerHeight,
                    value.depthViewFormat,
                    value.depthViewDimension,
                    value.textureWidth,
                    value.textureHeight,
                    value.textureMipLevels,
                    value.textureArraySize,
                    value.textureFormat,
                    value.textureBindFlags,
                    value.textureSampleCount,
                    value.sampledPixels,
                    value.inputSampleHash,
                    value.sampleHash,
                    value.changedSamples,
                    value.maximumInputOutputChannelDelta,
                    value.meanAbsoluteInputOutputDelta,
                    value.nonZeroSamples,
                    value.nonBlackSamples,
                    value.minimumChannels[0],
                    value.minimumChannels[1],
                    value.minimumChannels[2],
                    value.maximumChannels[0],
                    value.maximumChannels[1],
                    value.maximumChannels[2],
                    value.meanChannels[0],
                    value.meanChannels[1],
                    value.meanChannels[2]);
            }
            return 0;
        }

        void queueResourceProbeReport(ResourceProbeState& state) noexcept
        {
            state.snapshot.reportQueued = true;
            if (!QueueUserWorkItem(
                    reportResourceProbe,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                state.snapshot.reportQueued = false;
                ++state.snapshot.reportQueueFailures;
            }
        }

        DWORD WINAPI reportVisibleComposition(void*) noexcept
        {
            GfsdkResourceProbeSnapshot snapshot;
            {
                auto& state = resourceProbeState();
                std::scoped_lock lock(state.mutex);
                state.snapshot.visibleReportCompleted = true;
                snapshot = state.snapshot;
            }
            logging::info(
                "GFSDK stereo-visible DFComposite integration: ready={}, composed={}, terminal={}, attempts={}, frames={}, inputRejects={}, failures={}, lastCalls=[eye0={}/{}/{}/{}/{},eye1={}/{}/{}/{}/{}]. Each eye's plugin-owned R11G11B10_FLOAT input/output pair is retained for volumetric-delta composition at ImageSpace[126]; no Fallout or OpenVR image was modified at the DFComposite stage.",
                snapshot.visibleReady,
                snapshot.visibleComposed,
                snapshot.visibleTerminal,
                snapshot.visibleAttempts,
                snapshot.visibleFrames,
                snapshot.visibleInputRejects,
                snapshot.visibleFailures,
                snapshot.eyes[0].beginStatus,
                snapshot.eyes[0].getDepthStatus,
                snapshot.eyes[0].renderVolumeStatus,
                snapshot.eyes[0].endStatus,
                snapshot.eyes[0].applyLightingStatus,
                snapshot.eyes[1].beginStatus,
                snapshot.eyes[1].getDepthStatus,
                snapshot.eyes[1].renderVolumeStatus,
                snapshot.eyes[1].endStatus,
                snapshot.eyes[1].applyLightingStatus);
            return 0;
        }

        void queueVisibleCompositionReport(ResourceProbeState& state) noexcept
        {
            if (state.snapshot.visibleReportQueued) {
                return;
            }
            state.snapshot.visibleReportQueued = true;
            if (!QueueUserWorkItem(
                    reportVisibleComposition,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                state.snapshot.visibleReportQueued = false;
                ++state.snapshot.visibleReportQueueFailures;
            }
        }

        DWORD WINAPI reportVisibleFollowup(void*) noexcept
        {
            auto& state = resourceProbeState();
            GfsdkResourceProbeSnapshot snapshot;
            std::uint64_t ownedFrameEpoch{};
            std::uint32_t expectedPerEyeWidth{};
            std::uint32_t expectedPerEyeHeight{};
            {
                std::scoped_lock lock(state.mutex);
                snapshot = state.snapshot;
                ownedFrameEpoch =
                    state.visibleCompositionFrameEpoch.load(
                        std::memory_order_acquire);
                expectedPerEyeWidth = state.viewers.perEyeWidth;
                expectedPerEyeHeight = state.viewers.perEyeHeight;
            }
            state.visibleFollowupReportCompleted.store(
                true,
                std::memory_order_release);
            logging::info(
                "GFSDK stereo-visible follow-up: status={}, ready={}, composed={}, terminal={}, attempts={}, frames={}, inputRejects={}, rejection=[mask=0x{:X},statuses=[viewer={},medium={},light={},pass={}],dimensions={}x{}/expected={}x{}], failures={}, rendererLockContentions={}, sceneEpoch={}, ownedEpoch={}, ownership=[checks={},matches={},epochMismatches={},inputsUnavailable={},inputMismatches={},expected=0x{:X},actual=0x{:X}], outputBindings=[attempts={},bindings={},failures={}], lastCalls=[eye0={}/{}/{}/{}/{},eye1={}/{}/{}/{}/{}].",
                gfsdkResourceProbeStatusName(snapshot.status),
                snapshot.visibleReady,
                snapshot.visibleComposed,
                snapshot.visibleTerminal,
                snapshot.visibleAttempts,
                snapshot.visibleFrames,
                snapshot.visibleInputRejects,
                snapshot.visibleLastInputRejectMask,
                snapshot.visibleLastViewerStatus,
                snapshot.visibleLastMediumStatus,
                snapshot.visibleLastLightStatus,
                snapshot.visibleLastPassStatus,
                snapshot.visibleLastPerEyeWidth,
                snapshot.visibleLastPerEyeHeight,
                expectedPerEyeWidth,
                expectedPerEyeHeight,
                snapshot.visibleFailures,
                state.rendererLockContentions.load(
                    std::memory_order_relaxed),
                snapshot.sceneDepthFrameEpoch,
                ownedFrameEpoch,
                state.visibleOwnershipChecks.load(
                    std::memory_order_relaxed),
                state.visibleOwnershipMatches.load(
                    std::memory_order_relaxed),
                state.visibleOwnershipEpochMismatches.load(
                    std::memory_order_relaxed),
                state.visibleOwnershipInputsUnavailable.load(
                    std::memory_order_relaxed),
                state.visibleOwnershipInputMismatches.load(
                    std::memory_order_relaxed),
                state.visibleOwnershipExpectedInput.load(
                    std::memory_order_relaxed),
                state.visibleOwnershipActualInput.load(
                    std::memory_order_relaxed),
                state.visibleOutputBindingAttempts.load(
                    std::memory_order_relaxed),
                state.visibleOutputBindings.load(
                    std::memory_order_relaxed),
                state.visibleOutputBindingFailures.load(
                    std::memory_order_relaxed),
                snapshot.eyes[0].beginStatus,
                snapshot.eyes[0].getDepthStatus,
                snapshot.eyes[0].renderVolumeStatus,
                snapshot.eyes[0].endStatus,
                snapshot.eyes[0].applyLightingStatus,
                snapshot.eyes[1].beginStatus,
                snapshot.eyes[1].getDepthStatus,
                snapshot.eyes[1].renderVolumeStatus,
                snapshot.eyes[1].endStatus,
                snapshot.eyes[1].applyLightingStatus);
            return 0;
        }

        void queueVisibleFollowupReport(ResourceProbeState& state) noexcept
        {
            if (state.visibleFollowupReportQueued.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                return;
            }
            if (!QueueUserWorkItem(
                    reportVisibleFollowup,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                state.visibleFollowupReportQueued.store(
                    false,
                    std::memory_order_release);
                state.visibleFollowupReportQueueFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
        }

        [[nodiscard]] bool finishReadback(
            ResourceProbeState& state,
            ID3D11DeviceContext* context) noexcept
        {
            ++state.snapshot.readbackAttempts;
            bool allMapped = true;
            for (std::size_t eye = 0; eye < state.resources.size(); ++eye) {
                auto& output = state.snapshot.eyes[eye];
                D3D11_MAPPED_SUBRESOURCE inputMapped{};
                output.inputReadbackMapStatus = context->Map(
                    state.resources[eye].inputReadbackTexture.Get(),
                    0,
                    D3D11_MAP_READ,
                    D3D11_MAP_FLAG_DO_NOT_WAIT,
                    &inputMapped);
                if (output.inputReadbackMapStatus ==
                    DXGI_ERROR_WAS_STILL_DRAWING) {
                    allMapped = false;
                } else if (FAILED(output.inputReadbackMapStatus)) {
                    state.snapshot.status = eye == 0 ?
                        GfsdkResourceProbeStatus::firstInputReadbackFailed :
                        GfsdkResourceProbeStatus::secondInputReadbackFailed;
                    state.snapshot.completed = true;
                    releasePreparedState(state, false);
                    queueResourceProbeReport(state);
                    return true;
                } else {
                    if (!inputMapped.pData ||
                        inputMapped.RowPitch < output.viewerWidth * 4u) {
                        context->Unmap(
                            state.resources[eye].inputReadbackTexture.Get(),
                            0);
                        output.inputReadbackMapStatus = E_FAIL;
                        state.snapshot.status = eye == 0 ?
                            GfsdkResourceProbeStatus::firstInputReadbackFailed :
                            GfsdkResourceProbeStatus::secondInputReadbackFailed;
                        state.snapshot.completed = true;
                        releasePreparedState(state, false);
                        queueResourceProbeReport(state);
                        return true;
                    }
                    GfsdkResourceProbeEyeSnapshot inputSummary;
                    sampleReadback(
                        inputMapped,
                        output.viewerWidth,
                        output.viewerHeight,
                        inputSummary,
                        state.inputSampledPixels[eye]);
                    output.inputSampleHash = inputSummary.sampleHash;
                    context->Unmap(
                        state.resources[eye].inputReadbackTexture.Get(),
                        0);
                }

                D3D11_MAPPED_SUBRESOURCE mapped{};
                output.readbackMapStatus = context->Map(
                    state.resources[eye].readbackTexture.Get(),
                    0,
                    D3D11_MAP_READ,
                    D3D11_MAP_FLAG_DO_NOT_WAIT,
                    &mapped);
                if (output.readbackMapStatus ==
                    DXGI_ERROR_WAS_STILL_DRAWING) {
                    allMapped = false;
                    continue;
                }
                if (FAILED(output.readbackMapStatus)) {
                    state.snapshot.status = eye == 0 ?
                        GfsdkResourceProbeStatus::firstReadbackFailed :
                        GfsdkResourceProbeStatus::secondReadbackFailed;
                    state.snapshot.completed = true;
                    releasePreparedState(state, false);
                    queueResourceProbeReport(state);
                    return true;
                }
                if (!mapped.pData ||
                    mapped.RowPitch < output.viewerWidth * 4u) {
                    context->Unmap(
                        state.resources[eye].readbackTexture.Get(),
                        0);
                    output.readbackMapStatus = E_FAIL;
                    state.snapshot.status = eye == 0 ?
                        GfsdkResourceProbeStatus::firstReadbackFailed :
                        GfsdkResourceProbeStatus::secondReadbackFailed;
                    state.snapshot.completed = true;
                    releasePreparedState(state, false);
                    queueResourceProbeReport(state);
                    return true;
                }
                sampleReadback(
                    mapped,
                    output.viewerWidth,
                    output.viewerHeight,
                    output,
                    state.sampledPixels[eye]);
                context->Unmap(
                    state.resources[eye].readbackTexture.Get(),
                    0);
            }

            if (!allMapped) {
                if (state.snapshot.readbackAttempts < readbackAttemptLimit) {
                    return false;
                }
                state.snapshot.status =
                    GfsdkResourceProbeStatus::readbackTimedOut;
                state.snapshot.completed = true;
                releasePreparedState(state, false);
                queueResourceProbeReport(state);
                return true;
            }

            state.snapshot.readbackCompleted = true;
            state.snapshot.status = readbackStatus(
                state.snapshot,
                state.inputSampledPixels,
                state.sampledPixels);
            state.snapshot.succeeded =
                state.snapshot.status == GfsdkResourceProbeStatus::succeeded;
            state.snapshot.completed = true;
            state.readbackPending = false;
            if (state.snapshot.succeeded) {
                state.snapshot.visibleReady = true;
            } else {
                releasePreparedState(state, true);
            }
            queueResourceProbeReport(state);
            return true;
        }
    }

    void stageGfsdkResourceProbe(
        const GfsdkViewerDescPair& viewers,
        const GfsdkMediumDescAssembly& medium) noexcept
    {
        auto& state = resourceProbeState();
        std::scoped_lock lock(state.mutex);
        if (state.snapshot.completed || state.activePrepared) {
            return;
        }
        state.snapshot = {};
        state.visibleCompositionFrameEpoch.store(
            0,
            std::memory_order_release);
        state.visibleCompositionInput.store(
            nullptr,
            std::memory_order_release);
        state.visibleCompositionInputOwner.Reset();
        state.visibleOwnershipChecks.store(0, std::memory_order_release);
        state.visibleOwnershipMatches.store(0, std::memory_order_release);
        state.visibleOwnershipEpochMismatches.store(
            0,
            std::memory_order_release);
        state.visibleOwnershipInputsUnavailable.store(
            0,
            std::memory_order_release);
        state.visibleOwnershipInputMismatches.store(
            0,
            std::memory_order_release);
        state.visibleOwnershipExpectedInput.store(
            0,
            std::memory_order_release);
        state.visibleOwnershipActualInput.store(
            0,
            std::memory_order_release);
        state.visibleOutputBindingAttempts.store(
            0,
            std::memory_order_release);
        state.visibleOutputBindings.store(
            0,
            std::memory_order_release);
        state.visibleOutputBindingFailures.store(
            0,
            std::memory_order_release);
        state.visibleFollowupReportQueued.store(
            false,
            std::memory_order_release);
        state.visibleFollowupReportCompleted.store(
            false,
            std::memory_order_release);
        state.visibleFollowupReportQueueFailures.store(
            0,
            std::memory_order_release);
        state.dflightSceneDrawCompletions.store(
            0,
            std::memory_order_release);
        state.snapshot.staged = true;
        state.viewers = viewers;
        state.medium = medium;
        if (!viewers.valid || !medium.valid) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::inputsUnavailable;
        }
    }

    void stageGfsdkVolumeProbe(
        const GfsdkShadowMapDescAssembly& shadowMap,
        ID3D11ShaderResourceView* shadowSource,
        const GfsdkLightDescAssembly& light,
        const GfsdkDirectionalPassAssembly& pass) noexcept
    {
        auto& state = resourceProbeState();
        std::scoped_lock lock(state.mutex);
        if (state.snapshot.completed || state.snapshot.attempted ||
            !state.activePrepared || state.volumeInputsReady) {
            return;
        }
        if (!shadowMap.valid || !shadowSource || !light.valid || !pass.valid) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::waitingForVolumeInputs;
            return;
        }

        state.shadowMap = shadowMap;
        state.light = light;
        state.pass = pass;
        state.shadowSource = shadowSource;
        state.volumeInputsReady = true;
        state.snapshot.volumeStaged = true;
        state.snapshot.shadowSource = reinterpret_cast<std::uintptr_t>(
            shadowSource);
        state.snapshot.volumeBlendFactor = pass.volumeBlendFactor;
        state.snapshot.targetRaySize = pass.targetRaySize;
        state.snapshot.gridResolution = pass.gridResolution;
        state.snapshot.shadowBias = pass.shadowBias;
        state.snapshot.upsampleQuality = pass.upsampleQuality;
        state.snapshot.applyBlendFactor = pass.applyBlendFactor;
        state.snapshot.status = GfsdkResourceProbeStatus::prepared;
        state.sceneInputArmed.store(true, std::memory_order_release);
        logging::info(
            "Armed exact DFComposite scene-input acquisition after the complete GFSDK shadow, light, and directional-pass packet became ready.");
    }

    bool prepareGfsdkResourceProbe(ID3D11Device* device) noexcept
    {
        auto& state = resourceProbeState();
        std::scoped_lock lock(state.mutex);
        if (state.snapshot.completed) {
            return state.snapshot.succeeded;
        }
        if (state.activePrepared) {
            return true;
        }
        if (!state.snapshot.staged || !state.viewers.valid ||
            !state.medium.valid) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::inputsUnavailable;
            return false;
        }
        if (!device) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::deviceUnavailable;
            return false;
        }

        Microsoft::WRL::ComPtr<ID3D11Device1> device1;
        auto isolationResult = device->QueryInterface(
            __uuidof(ID3D11Device1),
            reinterpret_cast<void**>(device1.GetAddressOf()));
        if (SUCCEEDED(isolationResult)) {
            device->GetImmediateContext(
                state.immediateContext.GetAddressOf());
            isolationResult = state.immediateContext.As(&state.context1);
        }
        if (SUCCEEDED(isolationResult) && state.context1) {
            constexpr std::array featureLevels{
                D3D_FEATURE_LEVEL_11_1,
                D3D_FEATURE_LEVEL_11_0,
                D3D_FEATURE_LEVEL_10_1,
                D3D_FEATURE_LEVEL_10_0
            };
            D3D_FEATURE_LEVEL selectedFeatureLevel{};
            isolationResult = device1->CreateDeviceContextState(
                0,
                featureLevels.data(),
                static_cast<UINT>(featureLevels.size()),
                D3D11_SDK_VERSION,
                __uuidof(ID3D11Device),
                &selectedFeatureLevel,
                state.isolatedContextState.GetAddressOf());
        }
        state.snapshot.stateIsolationResult = isolationResult;
        state.snapshot.stateIsolationReady =
            SUCCEEDED(isolationResult) && state.immediateContext &&
            state.context1 && state.isolatedContextState;
        if (!state.snapshot.stateIsolationReady) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::stateIsolationUnavailable;
            releasePreparedState(state, false);
            return false;
        }

        if (!state.library.load()) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::libraryUnavailable;
            state.snapshot.libraryStatus = state.library.status();
            state.snapshot.libraryVersion = state.library.version();
            state.snapshot.libraryVersionStatus = state.library.versionStatus();
            state.snapshot.libraryWin32Error = state.library.win32Error();
            releasePreparedState(state, false);
            return false;
        }
        state.snapshot.libraryStatus = state.library.status();
        state.snapshot.libraryVersion = state.library.version();
        state.snapshot.libraryVersionStatus = state.library.versionStatus();
        state.snapshot.libraryWin32Error = state.library.win32Error();
        const auto& api = state.library.api();

        state.snapshot.openStatus[0] = api.openDx(
            gfsdkExpectedLibraryVersion,
            &state.contexts[0],
            device,
            0,
            nullptr);
        state.snapshot.eyes[0].context = reinterpret_cast<std::uintptr_t>(
            state.contexts[0]);
        if (state.snapshot.openStatus[0] != gfsdkSuccess ||
            !state.contexts[0]) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::firstOpenFailed;
            releasePreparedState(state, true);
            return false;
        }

        state.snapshot.openStatus[1] = api.openDx(
            gfsdkExpectedLibraryVersion,
            &state.contexts[1],
            device,
            0,
            nullptr);
        state.snapshot.eyes[1].context = reinterpret_cast<std::uintptr_t>(
            state.contexts[1]);
        if (state.snapshot.openStatus[1] != gfsdkSuccess ||
            !state.contexts[1]) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::secondOpenFailed;
            releasePreparedState(state, true);
            return false;
        }
        if (state.contexts[0] == state.contexts[1]) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::contextsAliased;
            releasePreparedState(state, true);
            return false;
        }

        for (std::size_t eye = 0; eye < state.resources.size(); ++eye) {
            state.snapshot.eyes[eye].viewerWidth =
                state.viewers.eyes[eye].viewportWidth;
            state.snapshot.eyes[eye].viewerHeight =
                state.viewers.eyes[eye].viewportHeight;
            const auto result = createEyeResources(
                device,
                state.viewers.eyes[eye],
                state.resources[eye]);
            state.snapshot.resourceCreationResult = result;
            if (FAILED(result)) {
                state.snapshot.status =
                    GfsdkResourceProbeStatus::resourceCreationFailed;
                releasePreparedState(state, true);
                return false;
            }
            state.visibleOutputSources[eye].store(
                state.resources[eye].colorSource.Get(),
                std::memory_order_release);
            state.visibleInputSources[eye].store(
                state.resources[eye].inputSource.Get(),
                std::memory_order_release);
        }
        state.snapshot.prepared = true;
        state.snapshot.status =
            GfsdkResourceProbeStatus::waitingForVolumeInputs;
        state.activePrepared = true;
        logging::info(
            "Prepared isolated GFSDK dual-context offscreen lighting probe on plugin-owned per-eye resources: dimensions={}x{}, formats=[color={},depth={},DSV={},SRV={}], contexts=[0x{:X},0x{:X}]. Renderer entry remains one-shot, non-blocking, and waits for synchronized shadow-volume inputs.",
            state.viewers.perEyeWidth,
            state.viewers.perEyeHeight,
            static_cast<std::uint32_t>(DXGI_FORMAT_R11G11B10_FLOAT),
            static_cast<std::uint32_t>(DXGI_FORMAT_R24G8_TYPELESS),
            static_cast<std::uint32_t>(DXGI_FORMAT_D24_UNORM_S8_UINT),
            static_cast<std::uint32_t>(DXGI_FORMAT_R24_UNORM_X8_TYPELESS),
            state.snapshot.eyes[0].context,
            state.snapshot.eyes[1].context);
        return true;
    }

    bool gfsdkResourceProbeSceneInputArmed() noexcept
    {
        return resourceProbeState().sceneInputArmed.load(
            std::memory_order_acquire);
    }

    bool gfsdkResourceProbeOwnsVisibleFrame(
        ID3D11DeviceContext* context,
        const std::uint64_t frameEpoch) noexcept
    {
        auto& state = resourceProbeState();
        const auto ownedFrameEpoch =
            state.visibleCompositionFrameEpoch.load(
                std::memory_order_acquire);
        if (ownedFrameEpoch == 0 || frameEpoch == 0) {
            return false;
        }

        state.visibleOwnershipChecks.fetch_add(
            1,
            std::memory_order_relaxed);
        if (ownedFrameEpoch != frameEpoch) {
            state.visibleOwnershipEpochMismatches.fetch_add(
                1,
                std::memory_order_relaxed);
            return false;
        }

        auto* const expectedInput =
            state.visibleCompositionInput.load(
                std::memory_order_acquire);
        auto* const nativeEye0 = state.visibleOutputSources[0].load(
            std::memory_order_acquire);
        auto* const nativeEye1 = state.visibleOutputSources[1].load(
            std::memory_order_acquire);
        auto* const nativeInput0 = state.visibleInputSources[0].load(
            std::memory_order_acquire);
        auto* const nativeInput1 = state.visibleInputSources[1].load(
            std::memory_order_acquire);
        state.visibleOwnershipExpectedInput.store(
            reinterpret_cast<std::uintptr_t>(expectedInput),
            std::memory_order_relaxed);
        if (!context || !expectedInput || !nativeEye0 || !nativeEye1 ||
            !nativeInput0 || !nativeInput1) {
            state.visibleOwnershipInputsUnavailable.fetch_add(
                1,
                std::memory_order_relaxed);
            queueVisibleFollowupReport(state);
            return false;
        }

        ID3D11ShaderResourceView* rawInputView{};
        context->PSGetShaderResources(0, 1, &rawInputView);
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> inputView;
        inputView.Attach(rawInputView);
        ID3D11Resource* rawInputResource{};
        if (inputView) {
            inputView->GetResource(&rawInputResource);
        }
        Microsoft::WRL::ComPtr<ID3D11Resource> inputResource;
        inputResource.Attach(rawInputResource);
        Microsoft::WRL::ComPtr<IUnknown> inputIdentity;
        if (!inputResource || FAILED(inputResource.As(&inputIdentity)) ||
            !inputIdentity) {
            state.visibleOwnershipInputsUnavailable.fetch_add(
                1,
                std::memory_order_relaxed);
            state.visibleOwnershipActualInput.store(
                0,
                std::memory_order_relaxed);
            queueVisibleFollowupReport(state);
            return false;
        }

        state.visibleOwnershipActualInput.store(
            reinterpret_cast<std::uintptr_t>(inputIdentity.Get()),
            std::memory_order_relaxed);
        if (state.visibleCompositionFrameEpoch.load(
                std::memory_order_acquire) != frameEpoch ||
            state.visibleCompositionInput.load(
                std::memory_order_acquire) != expectedInput) {
            state.visibleOwnershipEpochMismatches.fetch_add(
                1,
                std::memory_order_relaxed);
            return false;
        }
        if (inputIdentity.Get() != expectedInput) {
            state.visibleOwnershipInputMismatches.fetch_add(
                1,
                std::memory_order_relaxed);
            queueVisibleFollowupReport(state);
            return false;
        }

        state.visibleOwnershipMatches.fetch_add(
            1,
            std::memory_order_relaxed);
        queueVisibleFollowupReport(state);
        return true;
    }

    void observeGfsdkVisibleOutputPixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept
    {
        if (!context || context->GetType() !=
                D3D11_DEVICE_CONTEXT_IMMEDIATE) {
            return;
        }
        if (isSunbeamsNativeCompositePixelShader(shader)) {
            visibleOutputActiveContext.store(
                context,
                std::memory_order_release);
            return;
        }
        auto* expected = context;
        (void)visibleOutputActiveContext.compare_exchange_strong(
            expected,
            nullptr,
            std::memory_order_acq_rel,
            std::memory_order_relaxed);
    }

    ScopedGfsdkVisibleOutputBinding::ScopedGfsdkVisibleOutputBinding(
        ID3D11DeviceContext* context) noexcept :
        context_(context)
    {
        if (!context_ || context_->GetType() !=
                D3D11_DEVICE_CONTEXT_IMMEDIATE ||
            visibleOutputActiveContext.load(
                std::memory_order_acquire) != context_) {
            return;
        }

        auto& state = resourceProbeState();
        state.visibleOutputBindingAttempts.fetch_add(
            1,
            std::memory_order_relaxed);
        std::array<ID3D11ShaderResourceView*, 4> outputs{
            state.visibleOutputSources[0].load(
                std::memory_order_acquire),
            state.visibleOutputSources[1].load(
                std::memory_order_acquire),
            state.visibleInputSources[0].load(
                std::memory_order_acquire),
            state.visibleInputSources[1].load(
                std::memory_order_acquire)
        };
        if (!outputs[0] || !outputs[1] || !outputs[2] || !outputs[3] ||
            state.visibleCompositionFrameEpoch.load(
                std::memory_order_acquire) == 0) {
            state.visibleOutputBindingFailures.fetch_add(
                1,
                std::memory_order_relaxed);
            context_ = nullptr;
            return;
        }

        context_->PSGetShaderResources(
            2,
            static_cast<UINT>(previousViews_.size()),
            previousViews_.data());
        {
            ScopedShadowResourceObservationSuppression suppression;
            context_->PSSetShaderResources(
                2,
                static_cast<UINT>(outputs.size()),
                outputs.data());
        }
        active_ = true;
        state.visibleOutputBindings.fetch_add(
            1,
            std::memory_order_relaxed);
    }

    ScopedGfsdkVisibleOutputBinding::~ScopedGfsdkVisibleOutputBinding()
        noexcept
    {
        if (active_ && context_) {
            ScopedShadowResourceObservationSuppression suppression;
            context_->PSSetShaderResources(
                2,
                static_cast<UINT>(previousViews_.size()),
                previousViews_.data());
        }
        for (auto*& view : previousViews_) {
            if (view) {
                view->Release();
                view = nullptr;
            }
        }
    }

    void observeGfsdkDFLightDrawCompletion(
        ID3D11DeviceContext* context,
        std::uint32_t drawMethod) noexcept
    {
        auto& state = resourceProbeState();
        if (!context) {
            return;
        }
        const auto drawCompletions =
            state.dflightSceneDrawCompletions.fetch_add(
                1,
                std::memory_order_relaxed) +
            1;
        if (state.dflightSceneCaptureTerminal.load(
                std::memory_order_acquire)) {
            return;
        }
        std::unique_lock lock(state.mutex, std::try_to_lock);
        if (!lock.owns_lock() || !state.activePrepared ||
            state.snapshot.attempted ||
            context != state.immediateContext.Get() ||
            state.dflightSceneCaptureTerminal.load(
                std::memory_order_relaxed)) {
            return;
        }

        state.snapshot.dflightSceneCaptureAttempted = true;
        state.snapshot.dflightSceneDrawCompletions = drawCompletions;
        state.snapshot.dflightSceneDrawMethod = drawMethod;
        state.snapshot.dflightSceneTargetCount =
            static_cast<std::uint32_t>(
                state.dflightSceneTargetResources.size());
        std::array<ID3D11RenderTargetView*, 2> rawTargets{};
        context->OMGetRenderTargets(
            static_cast<UINT>(rawTargets.size()),
            rawTargets.data(),
            nullptr);
        std::array<Microsoft::WRL::ComPtr<ID3D11RenderTargetView>, 2>
            targets{};
        std::array<Microsoft::WRL::ComPtr<ID3D11Texture2D>, 2>
            sourceTextures{};
        Microsoft::WRL::ComPtr<ID3D11Device> device;
        context->GetDevice(device.GetAddressOf());
        bool valid = device != nullptr;
        // This is a bounded one-shot qualification, not a recurring render
        // path. Allocate both staging owners together so a partial MRT pair
        // can never be mistaken for a stereo scene-color contract.
        for (std::size_t targetIndex = 0;
             targetIndex < rawTargets.size();
             ++targetIndex) {
            targets[targetIndex].Attach(rawTargets[targetIndex]);
            auto& output = state.snapshot.dflightSceneTargets[targetIndex];
            output = {};
            output.context = reinterpret_cast<std::uintptr_t>(context);
            output.renderTargetIndex =
                static_cast<std::uint32_t>(targetIndex);
            output.renderTargetView = reinterpret_cast<std::uintptr_t>(
                targets[targetIndex].Get());
            if (!targets[targetIndex]) {
                output.resourceCreationResult = E_POINTER;
                valid = false;
                continue;
            }

            D3D11_RENDER_TARGET_VIEW_DESC viewDescription{};
            targets[targetIndex]->GetDesc(&viewDescription);
            output.viewFormat = viewDescription.Format;
            output.viewDimension = viewDescription.ViewDimension;
            ID3D11Resource* rawResource{};
            targets[targetIndex]->GetResource(&rawResource);
            Microsoft::WRL::ComPtr<ID3D11Resource> resource;
            resource.Attach(rawResource);
            output.resource = reinterpret_cast<std::uintptr_t>(rawResource);
            if (!resource || FAILED(resource.As(&sourceTextures[targetIndex])) ||
                !sourceTextures[targetIndex]) {
                output.resourceCreationResult = E_NOINTERFACE;
                valid = false;
                continue;
            }

            D3D11_TEXTURE2D_DESC description{};
            sourceTextures[targetIndex]->GetDesc(&description);
            output.textureWidth = description.Width;
            output.textureHeight = description.Height;
            output.textureMipLevels = description.MipLevels;
            output.textureArraySize = description.ArraySize;
            output.textureFormat = description.Format;
            output.textureBindFlags = description.BindFlags;
            output.textureSampleCount = description.SampleDesc.Count;
            output.bytesPerPixel = sceneTargetBytesPerPixel(
                description.Format);
            if (description.Width == 0 || description.Height == 0 ||
                description.MipLevels != 1 || description.ArraySize != 1 ||
                description.SampleDesc.Count != 1 ||
                output.bytesPerPixel < 4) {
                output.resourceCreationResult = E_NOTIMPL;
                valid = false;
                continue;
            }

            auto readbackDescription = description;
            readbackDescription.Usage = D3D11_USAGE_STAGING;
            readbackDescription.BindFlags = 0;
            readbackDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
            readbackDescription.MiscFlags = 0;
            output.resourceCreationResult = device->CreateTexture2D(
                &readbackDescription,
                nullptr,
                state.dflightSceneTargetResources[targetIndex]
                    .readbackTexture.ReleaseAndGetAddressOf());
            if (FAILED(output.resourceCreationResult)) {
                valid = false;
            }
        }

        if (valid) {
            for (std::size_t targetIndex = 0;
                 targetIndex < sourceTextures.size();
                 ++targetIndex) {
                context->CopyResource(
                    state.dflightSceneTargetResources[targetIndex]
                        .readbackTexture.Get(),
                    sourceTextures[targetIndex].Get());
                state.snapshot.dflightSceneTargets[targetIndex].captured =
                    true;
            }
            state.snapshot.dflightSceneCaptureIssued = true;
            state.dflightSceneReadbackPending = true;
        }
        state.dflightSceneCaptureTerminal.store(
            true,
            std::memory_order_release);
    }

    bool runGfsdkResourceProbeOnRendererThread(
        ID3D11DeviceContext* context,
        ID3D11Texture2D* submittedColor,
        ID3D11ShaderResourceView* submittedDepth,
        std::uint64_t sceneDepthFrameEpoch,
        const GfsdkViewerDescPair& viewers,
        const GfsdkMediumDescAssembly& medium,
        const GfsdkLightDescAssembly& light,
        const GfsdkDirectionalPassAssembly& pass) noexcept
    {
        auto& state = resourceProbeState();
        std::unique_lock lock(state.mutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            state.rendererLockContentions.fetch_add(
                1,
                std::memory_order_relaxed);
            if (state.visibleCompositionFrameEpoch.load(
                    std::memory_order_acquire) != 0) {
                queueVisibleFollowupReport(state);
            }
            return false;
        }
        if (state.dflightSceneReadbackPending && context &&
            !finishDFLightSceneTargetReadback(state, context)) {
            return false;
        }
        if (state.readbackPending) {
            if (!context || context != state.immediateContext.Get()) {
                state.snapshot.status =
                    GfsdkResourceProbeStatus::stateIsolationUnavailable;
                state.snapshot.completed = true;
                releasePreparedState(state, false);
                queueResourceProbeReport(state);
                return false;
            }
            if (!finishReadback(state, context) ||
                !state.snapshot.succeeded ||
                !state.snapshot.visibleReady) {
                return false;
            }
        }
        const auto visiblePass = state.snapshot.visibleReady &&
            state.snapshot.completed && state.snapshot.succeeded;
        if (!state.activePrepared || !state.volumeInputsReady ||
            (state.snapshot.attempted && !visiblePass) ||
            state.snapshot.visibleTerminal) {
            return false;
        }
        if (!context) {
            if (visiblePass) {
                ++state.snapshot.visibleFailures;
                state.snapshot.visibleTerminal = true;
                state.snapshot.visibleReady = false;
            } else {
                state.snapshot.attempted = true;
            }
            state.snapshot.status =
                GfsdkResourceProbeStatus::deviceUnavailable;
            state.snapshot.completed = true;
            releasePreparedState(state, true);
            if (visiblePass) {
                queueVisibleFollowupReport(state);
            } else {
                queueResourceProbeReport(state);
            }
            return false;
        }
        if (context != state.immediateContext.Get() || !state.context1 ||
            !state.isolatedContextState) {
            if (visiblePass) {
                ++state.snapshot.visibleFailures;
                state.snapshot.visibleTerminal = true;
                state.snapshot.visibleReady = false;
            } else {
                state.snapshot.attempted = true;
            }
            state.snapshot.status =
                GfsdkResourceProbeStatus::stateIsolationUnavailable;
            state.snapshot.completed = true;
            releasePreparedState(state, true);
            if (visiblePass) {
                queueVisibleFollowupReport(state);
            } else {
                queueResourceProbeReport(state);
            }
            return false;
        }
        if (visiblePass) {
            ++state.snapshot.visibleAttempts;
        }
        if (!acceptVisibleFrameInputs(
                state,
                viewers,
                medium,
                light,
                pass)) {
            if (visiblePass) {
                queueVisibleFollowupReport(state);
            }
            return false;
        }

        auto sceneInputStatus =
            GfsdkResourceProbeStatus::waitingForSceneInputs;
        bool isolatedRunEntered{};
        bool visibleOutputsPublished{};
        {
            ScopedShadowResourceObservationSuppression
                observationSuppression;
            ScopedContextState isolatedState(
                state.context1.Get(),
                state.isolatedContextState);
            if (isolatedState.active()) {
                isolatedRunEntered = true;
                // The submitted atlas can remain bound in the game's saved
                // output-merger state. Copy only after swapping that state
                // out so the void D3D11 copy commands cannot be discarded
                // because the source is still an active render target.
                sceneInputStatus = copySceneInputs(
                    state,
                    context,
                    submittedColor,
                    submittedDepth,
                    sceneDepthFrameEpoch,
                    !visiblePass);
                state.snapshot.status = sceneInputStatus;
                if (sceneInputStatus ==
                    GfsdkResourceProbeStatus::prepared) {
                    if (!visiblePass) {
                        state.snapshot.attempted = true;
                    }
                    runEye(state, context, 0);
                    runEye(state, context, 1);
                    if (completedStatus(state.snapshot) ==
                        GfsdkResourceProbeStatus::succeeded) {
                        if (visiblePass) {
                            visibleOutputsPublished =
                                publishVisibleOutputs(
                                    state,
                                    submittedColor);
                        } else {
                            for (auto& resources : state.resources) {
                                context->CopyResource(
                                    resources.readbackTexture.Get(),
                                    resources.colorTexture.Get());
                            }
                            state.snapshot.readbackIssued = true;
                        }
                    }
                }
            }
        }
        if (!isolatedRunEntered) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::stateIsolationUnavailable;
            state.snapshot.completed = true;
            releasePreparedState(state, true);
            if (visiblePass) {
                ++state.snapshot.visibleFailures;
                state.snapshot.visibleTerminal = true;
                state.snapshot.visibleReady = false;
                queueVisibleFollowupReport(state);
            } else {
                queueResourceProbeReport(state);
            }
            return false;
        }
        if (sceneInputStatus ==
            GfsdkResourceProbeStatus::waitingForSceneInputs) {
            if (visiblePass) {
                queueVisibleFollowupReport(state);
            }
            return false;
        }
        if (sceneInputStatus != GfsdkResourceProbeStatus::prepared) {
            if (visiblePass) {
                ++state.snapshot.visibleInputRejects;
                queueVisibleFollowupReport(state);
                return false;
            }
            state.snapshot.attempted = true;
            state.snapshot.completed = true;
            releasePreparedState(state, true);
            queueResourceProbeReport(state);
            return false;
        }

        state.snapshot.status = completedStatus(state.snapshot);
        if (visiblePass) {
            if (state.snapshot.status == GfsdkResourceProbeStatus::succeeded &&
                visibleOutputsPublished) {
                state.snapshot.visibleComposed = true;
                ++state.snapshot.visibleFrames;
                state.visibleCompositionFrameEpoch.store(
                    sceneDepthFrameEpoch,
                    std::memory_order_release);
                queueVisibleCompositionReport(state);
                return true;
            }
            ++state.snapshot.visibleFailures;
            state.snapshot.visibleTerminal = true;
            state.snapshot.visibleReady = false;
            releasePreparedState(state, true);
            queueVisibleFollowupReport(state);
            return false;
        }
        if (state.snapshot.status == GfsdkResourceProbeStatus::succeeded &&
            state.snapshot.readbackIssued) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::readbackPending;
            state.readbackPending = true;
            return false;
        }
        state.snapshot.succeeded =
            state.snapshot.status == GfsdkResourceProbeStatus::succeeded;
        state.snapshot.completed = true;
        releasePreparedState(state, true);
        queueResourceProbeReport(state);
        return state.snapshot.succeeded;
    }

    GfsdkResourceProbeSnapshot gfsdkResourceProbeSnapshot() noexcept
    {
        auto& state = resourceProbeState();
        std::scoped_lock lock(state.mutex);
        auto snapshot = state.snapshot;
        snapshot.visibleOwnershipChecks =
            state.visibleOwnershipChecks.load(
                std::memory_order_relaxed);
        snapshot.visibleOwnershipMatches =
            state.visibleOwnershipMatches.load(
                std::memory_order_relaxed);
        snapshot.visibleOwnershipEpochMismatches =
            state.visibleOwnershipEpochMismatches.load(
                std::memory_order_relaxed);
        snapshot.visibleOwnershipInputsUnavailable =
            state.visibleOwnershipInputsUnavailable.load(
                std::memory_order_relaxed);
        snapshot.visibleOwnershipInputMismatches =
            state.visibleOwnershipInputMismatches.load(
                std::memory_order_relaxed);
        snapshot.visibleOwnershipExpectedInput =
            state.visibleOwnershipExpectedInput.load(
                std::memory_order_relaxed);
        snapshot.visibleOwnershipActualInput =
            state.visibleOwnershipActualInput.load(
                std::memory_order_relaxed);
        snapshot.visibleOutputBindingAttempts =
            state.visibleOutputBindingAttempts.load(
                std::memory_order_relaxed);
        snapshot.visibleOutputBindings =
            state.visibleOutputBindings.load(
                std::memory_order_relaxed);
        snapshot.visibleOutputBindingFailures =
            state.visibleOutputBindingFailures.load(
                std::memory_order_relaxed);
        return snapshot;
    }

    const char* gfsdkResourceProbeStatusName(
        GfsdkResourceProbeStatus status) noexcept
    {
        switch (status) {
        case GfsdkResourceProbeStatus::notPrepared:
            return "not-prepared";
        case GfsdkResourceProbeStatus::inputsUnavailable:
            return "inputs-unavailable";
        case GfsdkResourceProbeStatus::deviceUnavailable:
            return "device-unavailable";
        case GfsdkResourceProbeStatus::libraryUnavailable:
            return "library-unavailable";
        case GfsdkResourceProbeStatus::firstOpenFailed:
            return "first-open-failed";
        case GfsdkResourceProbeStatus::secondOpenFailed:
            return "second-open-failed";
        case GfsdkResourceProbeStatus::contextsAliased:
            return "contexts-aliased";
        case GfsdkResourceProbeStatus::resourceCreationFailed:
            return "resource-creation-failed";
        case GfsdkResourceProbeStatus::stateIsolationUnavailable:
            return "state-isolation-unavailable";
        case GfsdkResourceProbeStatus::prepared:
            return "prepared";
        case GfsdkResourceProbeStatus::waitingForVolumeInputs:
            return "waiting-for-volume-inputs";
        case GfsdkResourceProbeStatus::waitingForSceneInputs:
            return "waiting-for-scene-inputs";
        case GfsdkResourceProbeStatus::sceneColorInvalid:
            return "scene-color-invalid";
        case GfsdkResourceProbeStatus::sceneDepthInvalid:
            return "scene-depth-invalid";
        case GfsdkResourceProbeStatus::firstBeginFailed:
            return "first-begin-failed";
        case GfsdkResourceProbeStatus::firstDepthFailed:
            return "first-depth-failed";
        case GfsdkResourceProbeStatus::firstVolumeFailed:
            return "first-volume-failed";
        case GfsdkResourceProbeStatus::firstEndFailed:
            return "first-end-failed";
        case GfsdkResourceProbeStatus::firstApplyFailed:
            return "first-apply-failed";
        case GfsdkResourceProbeStatus::secondBeginFailed:
            return "second-begin-failed";
        case GfsdkResourceProbeStatus::secondDepthFailed:
            return "second-depth-failed";
        case GfsdkResourceProbeStatus::secondVolumeFailed:
            return "second-volume-failed";
        case GfsdkResourceProbeStatus::secondEndFailed:
            return "second-end-failed";
        case GfsdkResourceProbeStatus::secondApplyFailed:
            return "second-apply-failed";
        case GfsdkResourceProbeStatus::internalDepthInvalid:
            return "internal-depth-invalid";
        case GfsdkResourceProbeStatus::internalDepthAliased:
            return "internal-depth-aliased";
        case GfsdkResourceProbeStatus::closeFailed:
            return "close-failed";
        case GfsdkResourceProbeStatus::readbackPending:
            return "readback-pending";
        case GfsdkResourceProbeStatus::firstReadbackFailed:
            return "first-readback-failed";
        case GfsdkResourceProbeStatus::secondReadbackFailed:
            return "second-readback-failed";
        case GfsdkResourceProbeStatus::firstInputReadbackFailed:
            return "first-input-readback-failed";
        case GfsdkResourceProbeStatus::secondInputReadbackFailed:
            return "second-input-readback-failed";
        case GfsdkResourceProbeStatus::readbackTimedOut:
            return "readback-timed-out";
        case GfsdkResourceProbeStatus::firstOutputEmpty:
            return "first-output-empty";
        case GfsdkResourceProbeStatus::secondOutputEmpty:
            return "second-output-empty";
        case GfsdkResourceProbeStatus::firstOutputUnchanged:
            return "first-output-unchanged";
        case GfsdkResourceProbeStatus::secondOutputUnchanged:
            return "second-output-unchanged";
        case GfsdkResourceProbeStatus::outputSamplesIdentical:
            return "output-samples-identical";
        case GfsdkResourceProbeStatus::succeeded:
            return "succeeded";
        default:
            return "unknown";
        }
    }
}
