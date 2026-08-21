#include "PCH.h"

#include "render/DFCompositeSceneProbe.h"

#include "render/DFCompositeSceneModel.h"
#include "render/DepthResourceDiagnostic.h"
#include "render/DFLightShadowDiagnostic.h"
#include "render/GfsdkDescriptors.h"
#include "render/GfsdkResourceProbe.h"
#include "render/GodraysDataDiagnostic.h"
#include "render/StereoCamera.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstdint>
#include <mutex>

namespace godrays::render
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr UINT sceneRadianceSlot = 10;
        constexpr UINT sceneDepthSlot = 7;
        constexpr std::size_t shaderRegistryCapacity = 512;
        constexpr std::size_t contextBindingCapacity = 8;
        constexpr std::uint32_t maximumAcquisitionAttempts = 512;
        constexpr std::size_t transitionTraceCapacity = 64;

        struct RegisteredShader
        {
            ComPtr<ID3D11PixelShader> owner;
            ID3D11PixelShader* identity{};
            DFCompositeShaderBinding binding{};
        };

        struct EnvironmentDrawCandidate
        {
            ComPtr<ID3D11ShaderResourceView> depthView;
            D3D11_SHADER_RESOURCE_VIEW_DESC colorViewDescription{};
            D3D11_SHADER_RESOURCE_VIEW_DESC depthViewDescription{};
            D3D11_TEXTURE2D_DESC colorDescription{};
            D3D11_TEXTURE2D_DESC depthDescription{};
            std::uint16_t contractPlusOne{};
            std::uint32_t drawMethod{};
        };

        struct ContextBinding
        {
            std::atomic<ID3D11DeviceContext*> context{};
            std::atomic_uint16_t environmentContractPlusOne{};
            std::atomic_bool passInvalidated{};
            std::mutex passMutex;
            DFCompositePassState passState{};
            EnvironmentDrawCandidate candidate{};
        };

        struct SceneProbeState
        {
            std::mutex registryMutex;
            std::array<RegisteredShader, shaderRegistryCapacity> shaders{};
            std::array<ContextBinding, contextBindingCapacity> bindings{};
            std::atomic_uint32_t publishedShaderCount{};
            std::atomic_uint32_t environmentShaderCount{};
            std::atomic_uint32_t boundaryShaderCount{};
            std::atomic_uint64_t environmentBindings{};
            std::atomic_uint64_t qualifyingDraws{};
            std::atomic_uint32_t acquisitionAttempts{};
            std::atomic_uint64_t processedFrameEpoch{};
            std::atomic_bool sourceAccepted{};
            std::atomic_bool completed{};
            std::atomic_bool terminal{};
            std::atomic_bool registryOverflowLogged{};
            std::atomic_bool invalidSourceLogged{};
            std::array<std::atomic_uint64_t, transitionTraceCapacity>
                transitionTrace{};
            std::atomic_uint32_t transitionTraceCount{};
            std::atomic_bool transitionTraceReportQueued{};
            std::atomic_bool transitionTraceReportCompleted{};
            std::atomic_uint64_t transitionTraceReportQueueFailures{};
            std::mutex snapshotMutex;
            DFCompositeSceneProbeSnapshot acceptedSource{};
        };

        [[nodiscard]] SceneProbeState& sceneProbeState() noexcept
        {
            static SceneProbeState value;
            return value;
        }

        DWORD WINAPI reportTransitionTrace(void*) noexcept
        {
            auto& state = sceneProbeState();
            state.transitionTraceReportCompleted.store(
                true,
                std::memory_order_release);
            logging::info(
                "Bounded DFComposite transition trace completed with {} entries. Fields are previous=[inFamily,environment], next=[inFamily,environment], complete, and candidate=[ready,environment].",
                transitionTraceCapacity);
            for (std::size_t index = 0;
                 index < transitionTraceCapacity;
                 ++index) {
                const auto encoded = state.transitionTrace[index].load(
                    std::memory_order_acquire);
                const auto previousInFamily = (encoded & 0x1u) != 0;
                const auto nextInFamily = (encoded & 0x2u) != 0;
                const auto completes = (encoded & 0x4u) != 0;
                const auto candidateReady = (encoded & 0x8u) != 0;
                const auto previousEnvironment =
                    static_cast<std::uint16_t>((encoded >> 4) & 0xFFFFu);
                const auto nextEnvironment =
                    static_cast<std::uint16_t>((encoded >> 20) & 0xFFFFu);
                const auto candidateEnvironment =
                    static_cast<std::uint16_t>((encoded >> 36) & 0xFFFFu);
                logging::info(
                    "DFComposite transition trace {}: previous=[{},{}], next=[{},{}], complete={}, candidate=[{},{}].",
                    index,
                    previousInFamily,
                    previousEnvironment,
                    nextInFamily,
                    nextEnvironment,
                    completes,
                    candidateReady,
                    candidateEnvironment);
            }
            return 0;
        }

        void captureTransitionTrace(
            SceneProbeState& state,
            const DFCompositePassState& previous,
            const DFCompositeShaderBinding& next,
            bool completes,
            bool candidateReady,
            std::uint16_t candidateEnvironment) noexcept
        {
            if (!gfsdkResourceProbeSceneInputArmed()) {
                return;
            }
            const auto index = state.transitionTraceCount.fetch_add(
                1,
                std::memory_order_relaxed);
            if (index >= transitionTraceCapacity) {
                return;
            }
            const auto encoded =
                static_cast<std::uint64_t>(previous.inDFComposite) |
                (static_cast<std::uint64_t>(next.isDFComposite) << 1) |
                (static_cast<std::uint64_t>(completes) << 2) |
                (static_cast<std::uint64_t>(candidateReady) << 3) |
                (static_cast<std::uint64_t>(
                     previous.lastEnvironmentContractPlusOne)
                 << 4) |
                (static_cast<std::uint64_t>(
                     next.environmentContractPlusOne)
                 << 20) |
                (static_cast<std::uint64_t>(candidateEnvironment) << 36);
            state.transitionTrace[index].store(
                encoded,
                std::memory_order_release);
            if (index + 1 != transitionTraceCapacity ||
                state.transitionTraceReportQueued.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                return;
            }
            if (QueueUserWorkItem(
                    reportTransitionTrace,
                    nullptr,
                    WT_EXECUTEDEFAULT) == 0) {
                state.transitionTraceReportQueueFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
        }

        [[nodiscard]] std::uint32_t checksumPrefix(
            std::uint16_t contractPlusOne) noexcept
        {
            if (contractPlusOne == 0 ||
                contractPlusOne > kDFCompositeEnvironmentContracts.size()) {
                return 0;
            }
            const auto& checksum = kDFCompositeEnvironmentContracts[
                contractPlusOne - 1].checksum;
            return (static_cast<std::uint32_t>(checksum[0]) << 24) |
                (static_cast<std::uint32_t>(checksum[1]) << 16) |
                (static_cast<std::uint32_t>(checksum[2]) << 8) |
                static_cast<std::uint32_t>(checksum[3]);
        }

        [[nodiscard]] DFCompositeShaderBinding bindingForShader(
            SceneProbeState& state,
            ID3D11PixelShader* shader) noexcept
        {
            if (!shader) {
                return {};
            }
            const auto count = state.publishedShaderCount.load(
                std::memory_order_acquire);
            for (std::uint32_t index = 0; index < count; ++index) {
                const auto& entry = state.shaders[index];
                if (entry.identity == shader) {
                    return entry.binding;
                }
            }
            return {};
        }

        [[nodiscard]] ContextBinding* contextBindingFor(
            SceneProbeState& state,
            ID3D11DeviceContext* context) noexcept
        {
            if (!context) {
                return nullptr;
            }
            for (auto& entry : state.bindings) {
                if (entry.context.load(std::memory_order_acquire) == context) {
                    return &entry;
                }
            }
            for (auto& entry : state.bindings) {
                ID3D11DeviceContext* empty{};
                if (entry.context.compare_exchange_strong(
                        empty,
                        context,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    return &entry;
                }
                if (empty == context) {
                    return &entry;
                }
            }
            return nullptr;
        }

        [[nodiscard]] bool acquireTexture(
            ID3D11ShaderResourceView* view,
            ComPtr<ID3D11Texture2D>& texture,
            D3D11_SHADER_RESOURCE_VIEW_DESC& viewDescription,
            D3D11_TEXTURE2D_DESC& textureDescription) noexcept
        {
            if (!view) {
                return false;
            }
            view->GetDesc(&viewDescription);
            ComPtr<ID3D11Resource> resource;
            view->GetResource(&resource);
            if (!resource || FAILED(resource.As(&texture)) || !texture) {
                return false;
            }
            texture->GetDesc(&textureDescription);
            return true;
        }

        [[nodiscard]] bool exactPackedSceneContract(
            const D3D11_SHADER_RESOURCE_VIEW_DESC& colorView,
            const D3D11_TEXTURE2D_DESC& color,
            const D3D11_SHADER_RESOURCE_VIEW_DESC& depthView,
            const D3D11_TEXTURE2D_DESC& depth,
            const D3D11_RENDER_TARGET_VIEW_DESC& outputView,
            const D3D11_TEXTURE2D_DESC& output) noexcept
        {
            return colorView.Format == DXGI_FORMAT_R11G11B10_FLOAT &&
                colorView.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
                colorView.Texture2D.MostDetailedMip == 0 &&
                colorView.Texture2D.MipLevels == 1 &&
                color.Width > 0 && color.Width % 2 == 0 &&
                color.Height > 0 && color.MipLevels == 1 &&
                color.ArraySize == 1 &&
                color.Format == DXGI_FORMAT_R11G11B10_FLOAT &&
                color.SampleDesc.Count == 1 &&
                depthView.Format == DXGI_FORMAT_R24_UNORM_X8_TYPELESS &&
                depthView.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
                depthView.Texture2D.MostDetailedMip == 0 &&
                depthView.Texture2D.MipLevels == 1 &&
                depth.Width == color.Width && depth.Height == color.Height &&
                depth.MipLevels == 1 && depth.ArraySize == 1 &&
                depth.Format == DXGI_FORMAT_R24G8_TYPELESS &&
                depth.SampleDesc.Count == 1 &&
                outputView.Format == DXGI_FORMAT_R11G11B10_FLOAT &&
                outputView.ViewDimension == D3D11_RTV_DIMENSION_TEXTURE2D &&
                outputView.Texture2D.MipSlice == 0 &&
                output.Width == color.Width &&
                output.Height == color.Height && output.MipLevels == 1 &&
                output.ArraySize == 1 &&
                output.Format == DXGI_FORMAT_R11G11B10_FLOAT &&
                output.SampleDesc.Count == 1 &&
                (output.BindFlags & D3D11_BIND_RENDER_TARGET) != 0;
        }

        void updateCompletion(SceneProbeState& state) noexcept
        {
            const auto probe = gfsdkResourceProbeSnapshot();
            if (probe.sceneInputsCopied) {
                state.sourceAccepted.store(true, std::memory_order_release);
            }
            if (probe.completed) {
                state.completed.store(true, std::memory_order_release);
            }
            if (probe.visibleTerminal ||
                (probe.completed && !probe.succeeded)) {
                state.terminal.store(true, std::memory_order_release);
            }
        }
    }

    void observeDFCompositePixelShaderCreated(
        const void* bytecode,
        std::size_t bytecodeLength,
        ID3D11PixelShader* shader) noexcept
    {
        if (!shader) {
            return;
        }
        const auto binding = classifyDFCompositeShader(
            bytecode,
            bytecodeLength);
        if (!binding.isDFComposite) {
            return;
        }

        auto& state = sceneProbeState();
        std::scoped_lock lock(state.registryMutex);
        const auto count = state.publishedShaderCount.load(
            std::memory_order_relaxed);
        for (std::uint32_t index = 0; index < count; ++index) {
            if (state.shaders[index].identity == shader) {
                return;
            }
        }
        if (count >= state.shaders.size()) {
            if (!state.registryOverflowLogged.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                logging::error(
                    "Exact DFComposite shader registry reached its fixed {}-entry capacity; additional identities remain fail-closed.",
                    state.shaders.size());
            }
            return;
        }
        auto& entry = state.shaders[count];
        entry.owner = shader;
        entry.identity = shader;
        entry.binding = binding;
        if (binding.environmentContractPlusOne != 0) {
            state.environmentShaderCount.fetch_add(1, std::memory_order_relaxed);
        } else {
            state.boundaryShaderCount.fetch_add(1, std::memory_order_relaxed);
        }
        state.publishedShaderCount.store(count + 1, std::memory_order_release);
    }

    void observeDFCompositePixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept
    {
        auto& state = sceneProbeState();
        auto* contextBinding = contextBindingFor(state, context);
        if (!contextBinding) {
            return;
        }
        const auto shaderBinding = bindingForShader(state, shader);
        const auto contract = shaderBinding.isDFComposite ?
            shaderBinding.environmentContractPlusOne :
            std::uint16_t{};
        contextBinding->environmentContractPlusOne.store(
            0,
            std::memory_order_release);
        std::unique_lock lock(contextBinding->passMutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            contextBinding->passInvalidated.store(
                true,
                std::memory_order_release);
            return;
        }
        if (contextBinding->passInvalidated.exchange(
                false,
                std::memory_order_acq_rel)) {
            contextBinding->passState = {};
            contextBinding->candidate = {};
        }
        contextBinding->passState = advanceDFCompositePass(
            contextBinding->passState,
            shaderBinding);
        if (!shaderBinding.isDFComposite) {
            contextBinding->candidate = {};
        }
        contextBinding->environmentContractPlusOne.store(
            contract,
            std::memory_order_release);
        if (contract != 0) {
            state.environmentBindings.fetch_add(1, std::memory_order_relaxed);
        }
    }

    void observeDFCompositeDrawCompletion(
        ID3D11DeviceContext* context,
        std::uint32_t drawMethod) noexcept
    {
        auto& state = sceneProbeState();
        if (!context || state.terminal.load(std::memory_order_acquire)) {
            return;
        }
        auto* binding = contextBindingFor(state, context);
        if (!binding) {
            return;
        }
        const auto contract = binding->environmentContractPlusOne.load(
            std::memory_order_acquire);
        if (contract == 0 || context->GetType() !=
                D3D11_DEVICE_CONTEXT_IMMEDIATE) {
            return;
        }
        if (!gfsdkResourceProbeSceneInputArmed()) {
            return;
        }

        std::array<ID3D11ShaderResourceView*, 2> rawViews{};
        context->PSGetShaderResources(
            sceneRadianceSlot,
            1,
            &rawViews[0]);
        context->PSGetShaderResources(
            sceneDepthSlot,
            1,
            &rawViews[1]);
        std::array<ComPtr<ID3D11ShaderResourceView>, 2> views{};
        views[0].Attach(rawViews[0]);
        views[1].Attach(rawViews[1]);
        ID3D11RenderTargetView* rawOutputView{};
        context->OMGetRenderTargets(1, &rawOutputView, nullptr);
        ComPtr<ID3D11RenderTargetView> outputView;
        outputView.Attach(rawOutputView);
        ComPtr<ID3D11Texture2D> colorTexture;
        ComPtr<ID3D11Texture2D> depthTexture;
        ComPtr<ID3D11Texture2D> outputTexture;
        D3D11_SHADER_RESOURCE_VIEW_DESC colorViewDescription{};
        D3D11_SHADER_RESOURCE_VIEW_DESC depthViewDescription{};
        D3D11_RENDER_TARGET_VIEW_DESC outputViewDescription{};
        D3D11_TEXTURE2D_DESC colorDescription{};
        D3D11_TEXTURE2D_DESC depthDescription{};
        D3D11_TEXTURE2D_DESC outputDescription{};
        ComPtr<ID3D11Resource> outputResource;
        if (outputView) {
            outputView->GetDesc(&outputViewDescription);
            outputView->GetResource(&outputResource);
            if (outputResource) {
                (void)outputResource.As(&outputTexture);
                if (outputTexture) {
                    outputTexture->GetDesc(&outputDescription);
                }
            }
        }
        const auto valid = acquireTexture(
                views[0].Get(),
                colorTexture,
                colorViewDescription,
                colorDescription) &&
            acquireTexture(
                views[1].Get(),
                depthTexture,
                depthViewDescription,
                depthDescription) &&
            outputTexture != nullptr &&
            exactPackedSceneContract(
                colorViewDescription,
                colorDescription,
                depthViewDescription,
                depthDescription,
                outputViewDescription,
                outputDescription);
        std::unique_lock lock(binding->passMutex, std::try_to_lock);
        if (!lock.owns_lock()) {
            binding->passInvalidated.store(true, std::memory_order_release);
            return;
        }
        if (binding->passInvalidated.exchange(
                false,
                std::memory_order_acq_rel)) {
            binding->passState = {};
            binding->candidate = {};
            return;
        }
        if (!binding->passState.inDFComposite ||
            binding->passState.lastEnvironmentContractPlusOne != contract) {
            binding->candidate = {};
            return;
        }
        if (!valid) {
            binding->candidate = {};
            if (!state.invalidSourceLogged.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                logging::info(
                    "Exact DFComposite environment draw observed before a compatible packed t10/t7 pair; acquisition remains armed for later draws.");
            }
            return;
        }
        binding->candidate.depthView = views[1];
        binding->candidate.colorViewDescription = colorViewDescription;
        binding->candidate.depthViewDescription = depthViewDescription;
        binding->candidate.colorDescription = colorDescription;
        binding->candidate.depthDescription = depthDescription;
        binding->candidate.contractPlusOne = contract;
        binding->candidate.drawMethod = drawMethod;
    }

    void observeDFCompositePixelShaderTransition(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* nextShader) noexcept
    {
        auto& state = sceneProbeState();
        if (!context || context->GetType() !=
                D3D11_DEVICE_CONTEXT_IMMEDIATE ||
            state.terminal.load(std::memory_order_acquire)) {
            return;
        }
        auto* binding = contextBindingFor(state, context);
        if (!binding) {
            return;
        }
        const auto nextBinding = bindingForShader(state, nextShader);
        EnvironmentDrawCandidate candidate;
        DFCompositePassState previousState;
        bool completes{};
        bool candidateReady{};
        std::uint16_t candidateEnvironment{};
        {
            std::unique_lock lock(binding->passMutex, std::try_to_lock);
            if (!lock.owns_lock()) {
                binding->passInvalidated.store(true, std::memory_order_release);
                return;
            }
            if (binding->passInvalidated.exchange(
                    false,
                    std::memory_order_acq_rel)) {
                binding->passState = {};
                binding->candidate = {};
                return;
            }
            previousState = binding->passState;
            completes = shouldCompleteDFCompositePass(
                previousState,
                nextBinding);
            candidateReady = binding->candidate.depthView.Get() != nullptr;
            candidateEnvironment = binding->candidate.contractPlusOne;
            if (completes) {
                candidate = binding->candidate;
                binding->candidate = {};
            }
        }
        captureTransitionTrace(
            state,
            previousState,
            nextBinding,
            completes,
            candidateReady,
            candidateEnvironment);
        if (!completes) {
            return;
        }

        if (!gfsdkResourceProbeSceneInputArmed()) {
            return;
        }
        const auto frameEpoch = currentDepthResourceFrameEpoch();
        if (frameEpoch == 0 || state.processedFrameEpoch.load(
                std::memory_order_acquire) >= frameEpoch) {
            return;
        }
        state.qualifyingDraws.fetch_add(1, std::memory_order_relaxed);

        const auto sourceAlreadyAccepted = state.sourceAccepted.load(
            std::memory_order_acquire);
        const auto attempt = sourceAlreadyAccepted ?
            state.acquisitionAttempts.load(std::memory_order_relaxed) :
            state.acquisitionAttempts.fetch_add(
                1,
                std::memory_order_relaxed) + 1;
        if (!sourceAlreadyAccepted &&
            attempt > maximumAcquisitionAttempts) {
            if (!state.terminal.exchange(true, std::memory_order_acq_rel)) {
                logging::warn(
                    "Exact DFComposite scene-input acquisition exhausted {} complete family exits without a valid packed t10/t7/OM target; GFSDK remained fail-closed.",
                    maximumAcquisitionAttempts);
            }
            return;
        }

        ID3D11RenderTargetView* rawOutputView{};
        context->OMGetRenderTargets(1, &rawOutputView, nullptr);
        ComPtr<ID3D11RenderTargetView> outputView;
        outputView.Attach(rawOutputView);
        ComPtr<ID3D11Texture2D> outputTexture;
        D3D11_RENDER_TARGET_VIEW_DESC outputViewDescription{};
        D3D11_TEXTURE2D_DESC outputDescription{};
        ComPtr<ID3D11Resource> outputResource;
        if (outputView) {
            outputView->GetDesc(&outputViewDescription);
            outputView->GetResource(&outputResource);
            if (outputResource) {
                (void)outputResource.As(&outputTexture);
                if (outputTexture) {
                    outputTexture->GetDesc(&outputDescription);
                }
            }
        }
        const auto valid = candidate.depthView.Get() != nullptr &&
            candidate.contractPlusOne != 0 && outputTexture != nullptr &&
            exactPackedSceneContract(
                candidate.colorViewDescription,
                candidate.colorDescription,
                candidate.depthViewDescription,
                candidate.depthDescription,
                outputViewDescription,
                outputDescription);
        if (!valid) {
            if (!state.invalidSourceLogged.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                logging::info(
                    "Complete DFComposite family exit lacked a compatible retained environment depth and packed OM target; acquisition remains armed for a later family.");
            }
            return;
        }
        auto processedFrameEpoch = state.processedFrameEpoch.load(
            std::memory_order_acquire);
        if (processedFrameEpoch >= frameEpoch ||
            !state.processedFrameEpoch.compare_exchange_strong(
                processedFrameEpoch,
                frameEpoch,
                std::memory_order_acq_rel,
                std::memory_order_acquire)) {
            return;
        }

        if (!sourceAlreadyAccepted) {
            std::scoped_lock lock(state.snapshotMutex);
            state.acceptedSource.contractPlusOne = candidate.contractPlusOne;
            state.acceptedSource.checksumPrefix = checksumPrefix(
                candidate.contractPlusOne);
            state.acceptedSource.drawMethod = candidate.drawMethod;
            state.acceptedSource.colorViewFormat =
                candidate.colorViewDescription.Format;
            state.acceptedSource.colorWidth = candidate.colorDescription.Width;
            state.acceptedSource.colorHeight =
                candidate.colorDescription.Height;
            state.acceptedSource.colorTextureFormat =
                candidate.colorDescription.Format;
            state.acceptedSource.depthViewFormat =
                candidate.depthViewDescription.Format;
            state.acceptedSource.depthWidth = candidate.depthDescription.Width;
            state.acceptedSource.depthHeight =
                candidate.depthDescription.Height;
            state.acceptedSource.depthTextureFormat =
                candidate.depthDescription.Format;
            state.acceptedSource.outputViewFormat =
                outputViewDescription.Format;
            state.acceptedSource.outputWidth = outputDescription.Width;
            state.acceptedSource.outputHeight = outputDescription.Height;
            state.acceptedSource.outputTextureFormat =
                outputDescription.Format;
        }

        const auto camera = captureStereoCameraSnapshot();
        const auto viewers = assembleGfsdkViewerDescs(
            camera,
            outputDescription.Width / 2u,
            outputDescription.Height,
            outputDescription.Width,
            outputDescription.Height);
        const auto godraysData = captureGodraysDataSnapshot();
        const auto medium = assembleGfsdkMediumDesc(godraysData);
        GfsdkLightDescAssembly light;
        GfsdkDirectionalPassAssembly pass;
        (void)acquireGfsdkDirectionalFrameInputs(
            viewers,
            godraysData.valid,
            godraysData.intensity,
            light,
            pass);
        (void)runGfsdkResourceProbeOnRendererThread(
            context,
            outputTexture.Get(),
            candidate.depthView.Get(),
            frameEpoch,
            viewers,
            medium,
            light,
            pass);
        updateCompletion(state);
        const auto sourceAcceptedNow = state.sourceAccepted.load(
            std::memory_order_acquire);
        if (!sourceAlreadyAccepted && sourceAcceptedNow) {
            logging::info(
                "Accepted complete DFComposite family exit after environment[{:02}] {:08X} draw method {}: retained PS-t10={}x{}/fmt{}, retained PS-t7={}x{}/viewFmt{}/textureFmt{}, final OM-RT0={}x{}/viewFmt{}/textureFmt{}. The qualification frame copied the family-complete composite into plugin-owned eyes without modifying the game image.",
                candidate.contractPlusOne,
                checksumPrefix(candidate.contractPlusOne),
                candidate.drawMethod,
                candidate.colorDescription.Width,
                candidate.colorDescription.Height,
                static_cast<std::uint32_t>(
                    candidate.colorDescription.Format),
                candidate.depthDescription.Width,
                candidate.depthDescription.Height,
                static_cast<std::uint32_t>(
                    candidate.depthViewDescription.Format),
                static_cast<std::uint32_t>(
                    candidate.depthDescription.Format),
                outputDescription.Width,
                outputDescription.Height,
                static_cast<std::uint32_t>(outputViewDescription.Format),
                static_cast<std::uint32_t>(outputDescription.Format));
        }
    }

    DFCompositeSceneProbeSnapshot dfCompositeSceneProbeSnapshot() noexcept
    {
        auto& state = sceneProbeState();
        DFCompositeSceneProbeSnapshot result;
        {
            std::scoped_lock lock(state.snapshotMutex);
            result = state.acceptedSource;
        }
        result.sourceAccepted = state.sourceAccepted.load(
            std::memory_order_acquire);
        result.completed = state.completed.load(std::memory_order_acquire);
        result.terminal = state.terminal.load(std::memory_order_acquire);
        result.registeredShaders = state.publishedShaderCount.load(
            std::memory_order_acquire);
        result.registeredEnvironmentShaders =
            state.environmentShaderCount.load(std::memory_order_relaxed);
        result.registeredBoundaryShaders = state.boundaryShaderCount.load(
            std::memory_order_relaxed);
        result.environmentBindings = state.environmentBindings.load(
            std::memory_order_relaxed);
        result.qualifyingDraws = state.qualifyingDraws.load(
            std::memory_order_relaxed);
        result.acquisitionAttempts = state.acquisitionAttempts.load(
            std::memory_order_relaxed);
        return result;
    }
}
