#include "PCH.h"

#include "render/GfsdkResourceProbe.h"

#include "render/GfsdkDescriptors.h"
#include "render/ShadowResourceDiagnostic.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <d3d11_1.h>
#include <wrl/client.h>

namespace godrays::render
{
    namespace
    {
        constexpr float probeDistanceScale = 1.0F;
        constexpr std::uint32_t probeTechnique = 0u;
        constexpr std::uint32_t probeBufferSize = 1u;
        constexpr bool probeEnable = true;
        constexpr std::uint32_t probeQuality = 1u;

        struct OwnedEyeResources
        {
            Microsoft::WRL::ComPtr<ID3D11Texture2D> colorTexture;
            Microsoft::WRL::ComPtr<ID3D11RenderTargetView> colorTarget;
            Microsoft::WRL::ComPtr<ID3D11Texture2D> depthTexture;
            Microsoft::WRL::ComPtr<ID3D11DepthStencilView> depthTarget;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> depthSource;

            void reset() noexcept
            {
                depthSource.Reset();
                depthTarget.Reset();
                depthTexture.Reset();
                colorTarget.Reset();
                colorTexture.Reset();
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
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> immediateContext;
            Microsoft::WRL::ComPtr<ID3D11DeviceContext1> context1;
            Microsoft::WRL::ComPtr<ID3DDeviceContextState>
                isolatedContextState;
            GfsdkResourceProbeSnapshot snapshot{};
            bool activePrepared{};
            bool volumeInputsReady{};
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

        void releasePreparedState(
            ResourceProbeState& state,
            bool publishCloseStatus) noexcept
        {
            // GFSDK owns device-local resources through each opaque context.
            // Close both contexts in reverse-open order before input resource
            // release and before unloading the verified library.
            closeContextsReverse(state, publishCloseStatus);
            for (auto& resources : state.resources) {
                resources.reset();
            }
            state.shadowSource.Reset();
            state.isolatedContextState.Reset();
            state.context1.Reset();
            state.immediateContext.Reset();
            state.library.reset();
            state.activePrepared = false;
            state.volumeInputsReady = false;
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
            colorDescription.Format = DXGI_FORMAT_R8G8B8A8_UNORM;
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

        void runEye(
            ResourceProbeState& state,
            ID3D11DeviceContext* deviceContext,
            std::size_t eyeIndex) noexcept
        {
            auto& output = state.snapshot.eyes[eyeIndex];
            const auto& resources = state.resources[eyeIndex];
            const auto& api = state.library.api();
            auto* const context = state.contexts[eyeIndex];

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
                "GFSDK dual-context offscreen lighting probe: staged={}, volumeStaged={}, prepared={}, attempted={}, completed={}, succeeded={}, status={}, library=[status={},version=0x{:08X}/{}], isolation=[ready={},result=0x{:08X}], open=[{},{}], closeReverse=[{},{}], resourceResult=0x{:08X}, shadow=0x{:X}, RenderVolume=[blend={},targetRaySize={},gridResolution={},bias={}], ApplyLighting=[upsampleQuality={},blend={},blendState=null], report=[queued={},completed={},failures={}]. Plugin-owned color targets were not submitted.",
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
                snapshot.volumeBlendFactor,
                snapshot.targetRaySize,
                snapshot.gridResolution,
                snapshot.shadowBias,
                snapshot.upsampleQuality,
                snapshot.applyBlendFactor,
                snapshot.reportQueued,
                snapshot.reportCompleted,
                snapshot.reportQueueFailures);
            for (std::size_t eye = 0; eye < snapshot.eyes.size(); ++eye) {
                const auto& value = snapshot.eyes[eye];
                logging::info(
                    "GFSDK offscreen lighting eye {}: calls=[Begin={},GetDepth={},RenderVolume={},End={},ApplyLighting={}], context=0x{:X}, borrowedDSV=0x{:X}, resource=0x{:X}, valid={}, viewer={}x{}, DSV=[format={},dimension={}], texture=[{}x{},mips={},array={},format={},bind=0x{:X},samples={}].",
                    eye,
                    value.beginStatus,
                    value.getDepthStatus,
                    value.renderVolumeStatus,
                    value.endStatus,
                    value.applyLightingStatus,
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
                    value.textureSampleCount);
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
        }
        state.snapshot.prepared = true;
        state.snapshot.status =
            GfsdkResourceProbeStatus::waitingForVolumeInputs;
        state.activePrepared = true;
        logging::info(
            "Prepared isolated GFSDK dual-context offscreen lighting probe on plugin-owned per-eye resources: dimensions={}x{}, formats=[color={},depth={},DSV={},SRV={}], contexts=[0x{:X},0x{:X}]. Renderer entry remains one-shot, non-blocking, and waits for synchronized shadow-volume inputs.",
            state.viewers.perEyeWidth,
            state.viewers.perEyeHeight,
            static_cast<std::uint32_t>(DXGI_FORMAT_R8G8B8A8_UNORM),
            static_cast<std::uint32_t>(DXGI_FORMAT_R24G8_TYPELESS),
            static_cast<std::uint32_t>(DXGI_FORMAT_D24_UNORM_S8_UINT),
            static_cast<std::uint32_t>(DXGI_FORMAT_R24_UNORM_X8_TYPELESS),
            state.snapshot.eyes[0].context,
            state.snapshot.eyes[1].context);
        return true;
    }

    bool runGfsdkResourceProbeOnRendererThread(
        ID3D11DeviceContext* context) noexcept
    {
        auto& state = resourceProbeState();
        std::unique_lock lock(state.mutex, std::try_to_lock);
        if (!lock.owns_lock() || !state.activePrepared ||
            !state.volumeInputsReady || state.snapshot.attempted) {
            return false;
        }
        state.snapshot.attempted = true;
        if (!context) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::deviceUnavailable;
            state.snapshot.completed = true;
            releasePreparedState(state, true);
            queueResourceProbeReport(state);
            return false;
        }
        if (context != state.immediateContext.Get() || !state.context1 ||
            !state.isolatedContextState) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::stateIsolationUnavailable;
            state.snapshot.completed = true;
            releasePreparedState(state, true);
            queueResourceProbeReport(state);
            return false;
        }

        bool isolatedRunEntered{};
        {
            ScopedShadowResourceObservationSuppression
                observationSuppression;
            ScopedContextState isolatedState(
                state.context1.Get(),
                state.isolatedContextState);
            if (isolatedState.active()) {
                isolatedRunEntered = true;
                constexpr float clearColor[4]{};
                for (auto& resources : state.resources) {
                    context->ClearRenderTargetView(
                        resources.colorTarget.Get(),
                        clearColor);
                    context->ClearDepthStencilView(
                        resources.depthTarget.Get(),
                        D3D11_CLEAR_DEPTH | D3D11_CLEAR_STENCIL,
                        1.0F,
                        0);
                }
                runEye(state, context, 0);
                runEye(state, context, 1);
            }
        }
        if (!isolatedRunEntered) {
            state.snapshot.status =
                GfsdkResourceProbeStatus::stateIsolationUnavailable;
            state.snapshot.completed = true;
            releasePreparedState(state, true);
            queueResourceProbeReport(state);
            return false;
        }

        state.snapshot.status = completedStatus(state.snapshot);
        releasePreparedState(state, true);
        if (state.snapshot.status == GfsdkResourceProbeStatus::succeeded &&
            (state.snapshot.closeStatus[0] != gfsdkSuccess ||
                state.snapshot.closeStatus[1] != gfsdkSuccess)) {
            state.snapshot.status = GfsdkResourceProbeStatus::closeFailed;
        }
        state.snapshot.succeeded =
            state.snapshot.status == GfsdkResourceProbeStatus::succeeded;
        state.snapshot.completed = true;
        queueResourceProbeReport(state);
        return state.snapshot.succeeded;
    }

    GfsdkResourceProbeSnapshot gfsdkResourceProbeSnapshot() noexcept
    {
        auto& state = resourceProbeState();
        std::scoped_lock lock(state.mutex);
        return state.snapshot;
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
        case GfsdkResourceProbeStatus::succeeded:
            return "succeeded";
        default:
            return "unknown";
        }
    }
}
