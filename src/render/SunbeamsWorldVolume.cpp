#include "PCH.h"

#include "render/SunbeamsWorldVolume.h"

#include "render/D3D11Bootstrap.h"
#include "render/DFLightShadowDiagnostic.h"
#include "render/DepthResourceDiagnostic.h"
#include "render/DirectionalShadowProjectionModel.h"
#include "render/ShadowResourceDiagnostic.h"
#include "render/StereoCamera.h"
#include "render/SunbeamsStereoFix.h"
#include "render/SunbeamsWorldFix.h"
#include "support/Logger.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <cmath>
#include <cstring>
#include <mutex>

namespace godrays::render
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr float worldVolumeContractMagic = 173.0F;

        struct alignas(16) SunbeamsWorldVolumeConstants final
        {
            float inverseComposite[2][16]{};
            float eyeOrigin[2][4]{};
            float shadowRows[2][3][4]{};
            float cascadeData[4]{};
            float sunDirection[4]{};
            float volumeData[4]{};
        };

        static_assert(sizeof(SunbeamsWorldVolumeConstants) == 304);
        static_assert(sizeof(SunbeamsWorldVolumeConstants) % 16 == 0);

        struct PredecessorDepth final
        {
            ComPtr<IUnknown> identity;
            ComPtr<ID3D11ShaderResourceView> view;
            std::uint64_t generation{};
            std::uint32_t width{};
            std::uint32_t height{};
        };

        struct Runtime final
        {
            std::mutex mutex;
            ComPtr<ID3D11Device> device;
            ComPtr<ID3D11Buffer> constants;
            PredecessorDepth predecessorDepth;
            std::int32_t lastResult{ E_PENDING };
            bool resourcesReady{};
            bool initializationFailed{};
            std::uint64_t lastShadowProducerSequence{};
            std::uint64_t lastPacketShadowBindingId{};
            std::uintptr_t lastShadowIdentity{};
            std::uintptr_t lastPacketReferenceIdentity{};
            std::uintptr_t lastComparisonSampler{};
            std::uint32_t lastShadowArraySize{};
            std::uint32_t lastComparisonSamplerFilter{};
            std::uint32_t lastComparisonFunction{};
            bool lastPacketReferenceMatchesPopulated{};
            std::array<float, 2> receiverBias{};
            std::array<std::array<std::array<float, 3>, 2>, 2>
                eyeOriginShadowCoordinate{};
        };

        Runtime& runtime() noexcept
        {
            static Runtime value;
            return value;
        }

        std::atomic<ID3D11DeviceContext*> activeContext{};
        std::atomic<std::uint64_t> predecessorCaptures{};
        std::atomic<std::uint64_t> bindingAttempts{};
        std::atomic<std::uint64_t> successfulBindings{};
        std::atomic<std::uint64_t> fallbackDraws{};
        std::atomic<std::uint64_t> restoreCount{};
        std::atomic<bool> firstReportQueued{};
        std::atomic<bool> firstReportCompleted{};

        [[nodiscard]] ComPtr<IUnknown> identity(IUnknown* value) noexcept
        {
            ComPtr<IUnknown> result;
            if (value) {
                (void)value->QueryInterface(
                    IID_PPV_ARGS(result.GetAddressOf()));
            }
            return result;
        }

        [[nodiscard]] bool finiteDirection(
            const std::array<float, 3>& direction) noexcept
        {
            float magnitudeSquared{};
            for (const auto value : direction) {
                if (!std::isfinite(value)) {
                    return false;
                }
                magnitudeSquared += value * value;
            }
            return std::isfinite(magnitudeSquared) &&
                magnitudeSquared > 0.99F && magnitudeSquared < 1.01F;
        }

        [[nodiscard]] bool describeTextureView(
            ID3D11ShaderResourceView* view,
            D3D11_SHADER_RESOURCE_VIEW_DESC& viewDescription,
            ComPtr<ID3D11Texture2D>& texture,
            D3D11_TEXTURE2D_DESC& textureDescription,
            ComPtr<IUnknown>& resourceIdentity) noexcept
        {
            if (!view) {
                return false;
            }
            ComPtr<ID3D11Resource> resource;
            view->GetDesc(&viewDescription);
            view->GetResource(resource.GetAddressOf());
            if (!resource || FAILED(resource.As(&texture)) || !texture) {
                return false;
            }
            texture->GetDesc(&textureDescription);
            resourceIdentity = identity(texture.Get());
            return resourceIdentity.Get() != nullptr;
        }

        [[nodiscard]] bool validPackedDepthView(
            ID3D11ShaderResourceView* view,
            PredecessorDepth& output) noexcept
        {
            D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription{};
            D3D11_TEXTURE2D_DESC textureDescription{};
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<IUnknown> resourceIdentity;
            if (!describeTextureView(
                    view,
                    viewDescription,
                    texture,
                    textureDescription,
                    resourceIdentity) ||
                viewDescription.Format !=
                    DXGI_FORMAT_R24_UNORM_X8_TYPELESS ||
                viewDescription.ViewDimension !=
                    D3D11_SRV_DIMENSION_TEXTURE2D ||
                textureDescription.Format !=
                    DXGI_FORMAT_R24G8_TYPELESS ||
                textureDescription.Width == 0 ||
                (textureDescription.Width & 1u) != 0 ||
                textureDescription.Height == 0 ||
                textureDescription.MipLevels != 1 ||
                textureDescription.ArraySize != 1 ||
                textureDescription.SampleDesc.Count != 1 ||
                (textureDescription.BindFlags &
                    D3D11_BIND_SHADER_RESOURCE) == 0) {
                return false;
            }
            output.identity = std::move(resourceIdentity);
            output.view = view;
            output.width = textureDescription.Width;
            output.height = textureDescription.Height;
            return true;
        }

        [[nodiscard]] bool validPackedSceneView(
            ID3D11ShaderResourceView* view,
            const PredecessorDepth& depth) noexcept
        {
            D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription{};
            D3D11_TEXTURE2D_DESC textureDescription{};
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<IUnknown> resourceIdentity;
            return describeTextureView(
                       view,
                       viewDescription,
                       texture,
                       textureDescription,
                       resourceIdentity) &&
                viewDescription.ViewDimension ==
                    D3D11_SRV_DIMENSION_TEXTURE2D &&
                textureDescription.Width == depth.width &&
                textureDescription.Height == depth.height &&
                textureDescription.ArraySize == 1 &&
                textureDescription.SampleDesc.Count == 1 &&
                (textureDescription.BindFlags &
                    D3D11_BIND_SHADER_RESOURCE) != 0;
        }

        [[nodiscard]] bool validDirectionalShadowView(
            ID3D11ShaderResourceView* view,
            ID3D11SamplerState* sampler,
            ID3D11Device* expectedDevice,
            const std::uintptr_t expectedResourceIdentity,
            ComPtr<IUnknown>& resourceIdentity,
            std::uint32_t& arraySize) noexcept
        {
            D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription{};
            D3D11_TEXTURE2D_DESC textureDescription{};
            ComPtr<ID3D11Texture2D> texture;
            ComPtr<IUnknown> capturedIdentity;
            ComPtr<ID3D11Device> viewDevice;
            ComPtr<ID3D11Device> samplerDevice;
            if (!sampler || !expectedDevice ||
                !describeTextureView(
                    view,
                    viewDescription,
                    texture,
                    textureDescription,
                    capturedIdentity)) {
                return false;
            }
            view->GetDevice(viewDevice.GetAddressOf());
            sampler->GetDevice(samplerDevice.GetAddressOf());
            constexpr std::uint32_t requiredBindFlags =
                D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            if (viewDevice.Get() != expectedDevice ||
                samplerDevice.Get() != expectedDevice ||
                viewDescription.Format != DXGI_FORMAT_R16_UNORM ||
                viewDescription.ViewDimension !=
                    D3D11_SRV_DIMENSION_TEXTURE2DARRAY ||
                viewDescription.Texture2DArray.MostDetailedMip != 0 ||
                viewDescription.Texture2DArray.MipLevels != 1 ||
                viewDescription.Texture2DArray.FirstArraySlice != 0 ||
                viewDescription.Texture2DArray.ArraySize < 2 ||
                viewDescription.Texture2DArray.ArraySize > 4 ||
                textureDescription.Width != 8192 ||
                textureDescription.Height != 8192 ||
                textureDescription.MipLevels != 1 ||
                textureDescription.ArraySize !=
                    viewDescription.Texture2DArray.ArraySize ||
                textureDescription.Format != DXGI_FORMAT_R16_TYPELESS ||
                (textureDescription.BindFlags & requiredBindFlags) !=
                    requiredBindFlags ||
                textureDescription.SampleDesc.Count != 1) {
                return false;
            }
            if (expectedResourceIdentity == 0 ||
                reinterpret_cast<std::uintptr_t>(capturedIdentity.Get()) !=
                    expectedResourceIdentity) {
                return false;
            }
            resourceIdentity = std::move(capturedIdentity);
            arraySize = textureDescription.ArraySize;
            return true;
        }

        [[nodiscard]] bool initializeResourcesLocked(
            Runtime& state,
            ID3D11DeviceContext* context) noexcept
        {
            if (state.resourcesReady) {
                return true;
            }
            if (state.initializationFailed || !context) {
                return false;
            }

            ComPtr<ID3D11Device> device;
            context->GetDevice(device.GetAddressOf());
            const auto bootstrap = d3d11BootstrapSnapshot();
            if (!device || !bootstrap.deviceCaptured ||
                bootstrap.device != reinterpret_cast<std::uintptr_t>(
                    device.Get())) {
                state.lastResult = E_NOINTERFACE;
                state.initializationFailed = true;
                return false;
            }

            D3D11_BUFFER_DESC constantDescription{};
            constantDescription.ByteWidth =
                sizeof(SunbeamsWorldVolumeConstants);
            constantDescription.Usage = D3D11_USAGE_DYNAMIC;
            constantDescription.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            constantDescription.CPUAccessFlags = D3D11_CPU_ACCESS_WRITE;
            auto result = device->CreateBuffer(
                &constantDescription,
                nullptr,
                state.constants.GetAddressOf());

            state.lastResult = result;
            state.resourcesReady = SUCCEEDED(result) && state.constants;
            state.initializationFailed = !state.resourcesReady;
            if (state.resourcesReady) {
                state.device = std::move(device);
            }
            return state.resourcesReady;
        }

        [[nodiscard]] bool uploadConstantsLocked(
            Runtime& state,
            ID3D11DeviceContext* context,
            const StereoCameraSnapshot& camera,
            const DirectionalShadowFrame& shadow,
            const SunbeamsWorldSource& sun) noexcept
        {
            std::array<
                directional_shadow_projection_model::CascadeInput,
                directional_shadow_projection_model::cascadeCount>
                projectionInput{};
            for (std::size_t cascade = 0;
                 cascade < projectionInput.size();
                 ++cascade) {
                const auto& source = shadow.cascades[cascade];
                projectionInput[cascade] = {
                    .active = source.active &&
                        source.nativeProjectionPopulated &&
                        source.builderBasisFinite &&
                        source.builderPositionFinite,
                    .splitDistance = source.splitDistance,
                    .nativeTextureProjection = source.nativeProjection,
                    .builderBasis = source.builderBasis,
                    .builderPosition = source.builderPosition
                };
            }
            const auto projection =
                directional_shadow_projection_model::buildAbsoluteWorldRows(
                    projectionInput);
            const auto depthState = depthResourceDiagnosticSnapshot();
            if (!projection.valid || !camera.valid || !sun.valid ||
                !finiteDirection(sun.direction) ||
                depthState.depthComparison == 0) {
                state.lastResult = E_PENDING;
                return false;
            }

            D3D11_MAPPED_SUBRESOURCE mapped{};
            const auto result = context->Map(
                state.constants.Get(),
                0,
                D3D11_MAP_WRITE_DISCARD,
                0,
                &mapped);
            state.lastResult = result;
            if (FAILED(result) || !mapped.pData) {
                return false;
            }

            auto* constants = static_cast<SunbeamsWorldVolumeConstants*>(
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
                    constants->eyeOrigin[eye]);
            }
            for (std::size_t cascade = 0;
                 cascade < projection.absoluteWorldRows.size();
                 ++cascade) {
                for (std::size_t row = 0;
                     row < projection.absoluteWorldRows[cascade].size();
                     ++row) {
                    std::copy(
                        projection.absoluteWorldRows[cascade][row].begin(),
                        projection.absoluteWorldRows[cascade][row].end(),
                        constants->shadowRows[cascade][row]);
                }
            }
            constants->cascadeData[0] = projection.splitDistances[0];
            constants->cascadeData[1] = projection.splitDistances[1];
            constants->cascadeData[2] = static_cast<float>(
                depthState.depthComparison);
            constants->cascadeData[3] = worldVolumeContractMagic;
            std::copy(
                sun.direction.begin(),
                sun.direction.end(),
                constants->sunDirection);
            constants->sunDirection[3] = 0.55F;
            constants->volumeData[0] = projection.splitDistances[1];
            constants->volumeData[1] = 24.0F;
            constants->volumeData[2] = projection.receiverBias[0];
            constants->volumeData[3] = projection.receiverBias[1];
            state.receiverBias = projection.receiverBias;
            for (std::size_t eye = 0; eye < 2; ++eye) {
                for (std::size_t cascade = 0; cascade < 2; ++cascade) {
                    for (std::size_t row = 0; row < 3; ++row) {
                        const auto& projectionRow =
                            projection.absoluteWorldRows[cascade][row];
                        auto coordinate = projectionRow[3];
                        for (std::size_t component = 0;
                             component < 3;
                             ++component) {
                            coordinate += projectionRow[component] *
                                camera.origin[eye][component];
                        }
                        state.eyeOriginShadowCoordinate[eye][cascade][row] =
                            coordinate;
                    }
                }
            }
            context->Unmap(state.constants.Get(), 0);
            return true;
        }

        DWORD WINAPI reportFirstWorldVolumeBinding(void*) noexcept
        {
            firstReportCompleted.store(true, std::memory_order_release);
            const auto snapshot = sunbeamsWorldVolumeSnapshot();
            logging::info(
                "Retained Sunbeams world-volume binding active: depth=0x{:X}/{}x{}, populatedShadow=0x{:X}/array{}, samplerPacketShadow=0x{:X}, packetMatch={}, projectionSequence={}, samplerBindingId={}, sampler=0x{:X}/filter{}/comparison{}, successfulBindings={}, fallbackDraws={}, lastResult=0x{:08X}, receiverBias=[{},{}], eyeOriginShadow=[eye0=[{},{},{}]/[{},{},{}],eye1=[{},{},{}]/[{},{},{}]].",
                snapshot.depthIdentity,
                snapshot.depthWidth,
                snapshot.depthHeight,
                snapshot.shadowIdentity,
                snapshot.shadowArraySize,
                snapshot.packetReferenceIdentity,
                snapshot.packetReferenceMatchesPopulated,
                snapshot.shadowProducerSequence,
                snapshot.packetShadowBindingId,
                snapshot.comparisonSampler,
                snapshot.comparisonSamplerFilter,
                snapshot.comparisonFunction,
                snapshot.successfulBindings,
                snapshot.fallbackDraws,
                static_cast<std::uint32_t>(snapshot.lastResult),
                snapshot.receiverBias[0],
                snapshot.receiverBias[1],
                snapshot.eyeOriginShadowCoordinate[0][0][0],
                snapshot.eyeOriginShadowCoordinate[0][0][1],
                snapshot.eyeOriginShadowCoordinate[0][0][2],
                snapshot.eyeOriginShadowCoordinate[0][1][0],
                snapshot.eyeOriginShadowCoordinate[0][1][1],
                snapshot.eyeOriginShadowCoordinate[0][1][2],
                snapshot.eyeOriginShadowCoordinate[1][0][0],
                snapshot.eyeOriginShadowCoordinate[1][0][1],
                snapshot.eyeOriginShadowCoordinate[1][0][2],
                snapshot.eyeOriginShadowCoordinate[1][1][0],
                snapshot.eyeOriginShadowCoordinate[1][1][1],
                snapshot.eyeOriginShadowCoordinate[1][1][2]);
            return 0;
        }

        void queueFirstWorldVolumeBindingReport() noexcept
        {
            bool expected{};
            if (!firstReportQueued.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel,
                    std::memory_order_relaxed)) {
                return;
            }
            if (!QueueUserWorkItem(
                    reportFirstWorldVolumeBinding,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                firstReportQueued.store(false, std::memory_order_release);
            }
        }
    }

    void observeSunbeamsWorldVolumeTransition(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* nextShader) noexcept
    {
        if (!context || context->GetType() !=
                D3D11_DEVICE_CONTEXT_IMMEDIATE ||
            !isSunbeamsStereoPixelShader(nextShader)) {
            return;
        }

        ID3D11ShaderResourceView* rawDepth{};
        context->PSGetShaderResources(0, 1, &rawDepth);
        ComPtr<ID3D11ShaderResourceView> depth;
        depth.Attach(rawDepth);
        PredecessorDepth captured;
        if (!validPackedDepthView(depth.Get(), captured)) {
            auto& state = runtime();
            std::scoped_lock lock(state.mutex);
            state.predecessorDepth = {};
            return;
        }

        auto& state = runtime();
        std::scoped_lock lock(state.mutex);
        captured.generation = state.predecessorDepth.generation + 1;
        state.predecessorDepth = std::move(captured);
        predecessorCaptures.fetch_add(1, std::memory_order_relaxed);
    }

    void observeSunbeamsWorldVolumePixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept
    {
        if (!context || context->GetType() !=
                D3D11_DEVICE_CONTEXT_IMMEDIATE) {
            return;
        }
        if (isSunbeamsStereoPixelShader(shader)) {
            activeContext.store(context, std::memory_order_release);
            return;
        }
        auto* expected = context;
        (void)activeContext.compare_exchange_strong(
            expected,
            nullptr,
            std::memory_order_acq_rel,
            std::memory_order_relaxed);
    }

    ScopedSunbeamsWorldVolumeBinding::ScopedSunbeamsWorldVolumeBinding(
        ID3D11DeviceContext* context) noexcept :
        context_(context)
    {
        if (!context_ || context_->GetType() !=
                D3D11_DEVICE_CONTEXT_IMMEDIATE ||
            activeContext.load(std::memory_order_acquire) != context_) {
            return;
        }
        bindingAttempts.fetch_add(1, std::memory_order_relaxed);

        DirectionalShadowFrame shadow;
        SunbeamsWorldSource sun;
        DFLightPacketShadowBindingSnapshot packetShadowBinding;
        ComPtr<ID3D11ShaderResourceView> packetShadow;
        ComPtr<ID3D11SamplerState> packetComparisonSampler;
        const auto camera = captureStereoCameraSnapshot();
        if (!acquireDirectionalShadowFrame(shadow) ||
            !acquireDFLightPacketShadowBinding(
                packetShadowBinding,
                packetShadow,
                packetComparisonSampler) ||
            !acquireSunbeamsWorldSource(sun) || !camera.valid) {
            fallbackDraws.fetch_add(1, std::memory_order_relaxed);
            return;
        }

        ID3D11ShaderResourceView* rawScene{};
        context_->PSGetShaderResources(0, 1, &rawScene);
        ComPtr<ID3D11ShaderResourceView> scene;
        scene.Attach(rawScene);

        ComPtr<ID3D11ShaderResourceView> depth;
        ComPtr<ID3D11Buffer> constants;
        ComPtr<IUnknown> populatedShadowIdentity;
        ComPtr<IUnknown> packetReferenceIdentity;
        std::uint32_t populatedShadowArraySize{};
        {
            auto& state = runtime();
            std::scoped_lock lock(state.mutex);
            if (!state.predecessorDepth.view ||
                !validPackedSceneView(
                    scene.Get(),
                    state.predecessorDepth) ||
                !initializeResourcesLocked(state, context_) ||
                !validDirectionalShadowView(
                    shadow.shadowView.Get(),
                    packetComparisonSampler.Get(),
                    state.device.Get(),
                    shadow.resourceIdentity,
                    populatedShadowIdentity,
                    populatedShadowArraySize) ||
                !uploadConstantsLocked(
                    state,
                    context_,
                    camera,
                    shadow,
                    sun)) {
                fallbackDraws.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            depth = state.predecessorDepth.view;
            constants = state.constants;
            D3D11_SHADER_RESOURCE_VIEW_DESC packetViewDescription{};
            D3D11_TEXTURE2D_DESC packetTextureDescription{};
            ComPtr<ID3D11Texture2D> packetTexture;
            (void)describeTextureView(
                packetShadow.Get(),
                packetViewDescription,
                packetTexture,
                packetTextureDescription,
                packetReferenceIdentity);
            state.lastShadowProducerSequence = shadow.producerSequence;
            state.lastPacketShadowBindingId =
                packetShadowBinding.bindingId;
            state.lastShadowIdentity = reinterpret_cast<std::uintptr_t>(
                populatedShadowIdentity.Get());
            state.lastPacketReferenceIdentity =
                reinterpret_cast<std::uintptr_t>(
                    packetReferenceIdentity.Get());
            state.lastPacketReferenceMatchesPopulated =
                packetReferenceIdentity.Get() ==
                populatedShadowIdentity.Get();
            state.lastComparisonSampler =
                packetShadowBinding.comparisonSampler;
            state.lastShadowArraySize = populatedShadowArraySize;
            state.lastComparisonSamplerFilter =
                packetShadowBinding.comparisonSamplerFilter;
            state.lastComparisonFunction =
                packetShadowBinding.comparisonFunction;
        }

        ID3D11ShaderResourceView* previousResources[2]{};
        context_->PSGetShaderResources(2, 2, previousResources);
        for (std::size_t index = 0;
             index < previousResources_.size();
             ++index) {
            previousResources_[index].Attach(previousResources[index]);
        }
        ID3D11SamplerState* previousSampler{};
        context_->PSGetSamplers(2, 1, &previousSampler);
        previousSampler_.Attach(previousSampler);
        ID3D11Buffer* previousConstants{};
        context_->PSGetConstantBuffers(3, 1, &previousConstants);
        previousConstants_.Attach(previousConstants);

        const std::array<ID3D11ShaderResourceView*, 2> resources{
            depth.Get(),
            shadow.shadowView.Get()
        };
        auto* sampler = packetComparisonSampler.Get();
        auto* constantBuffer = constants.Get();
        {
            ScopedShadowResourceObservationSuppression suppression;
            context_->PSSetShaderResources(
                2,
                static_cast<UINT>(resources.size()),
                resources.data());
            context_->PSSetSamplers(2, 1, &sampler);
            context_->PSSetConstantBuffers(3, 1, &constantBuffer);
        }
        active_ = true;
        successfulBindings.fetch_add(1, std::memory_order_relaxed);
        queueFirstWorldVolumeBindingReport();
    }

    ScopedSunbeamsWorldVolumeBinding::~ScopedSunbeamsWorldVolumeBinding()
        noexcept
    {
        if (!active_ || !context_) {
            return;
        }
        const std::array<ID3D11ShaderResourceView*, 2> resources{
            previousResources_[0].Get(),
            previousResources_[1].Get()
        };
        auto* sampler = previousSampler_.Get();
        auto* constants = previousConstants_.Get();
        {
            ScopedShadowResourceObservationSuppression suppression;
            context_->PSSetShaderResources(
                2,
                static_cast<UINT>(resources.size()),
                resources.data());
            context_->PSSetSamplers(2, 1, &sampler);
            context_->PSSetConstantBuffers(3, 1, &constants);
        }
        restoreCount.fetch_add(1, std::memory_order_relaxed);
    }

    SunbeamsWorldVolumeSnapshot sunbeamsWorldVolumeSnapshot() noexcept
    {
        SunbeamsWorldVolumeSnapshot result;
        auto& state = runtime();
        {
            std::scoped_lock lock(state.mutex);
            result.resourcesReady = state.resourcesReady;
            result.predecessorDepthReady =
                state.predecessorDepth.view.Get() != nullptr;
            result.lastResult = state.lastResult;
            result.shadowProducerSequence =
                state.lastShadowProducerSequence;
            result.packetShadowBindingId =
                state.lastPacketShadowBindingId;
            result.depthIdentity = reinterpret_cast<std::uintptr_t>(
                state.predecessorDepth.identity.Get());
            result.shadowIdentity = state.lastShadowIdentity;
            result.packetReferenceIdentity =
                state.lastPacketReferenceIdentity;
            result.comparisonSampler = state.lastComparisonSampler;
            result.depthWidth = state.predecessorDepth.width;
            result.depthHeight = state.predecessorDepth.height;
            result.shadowArraySize = state.lastShadowArraySize;
            result.comparisonSamplerFilter =
                state.lastComparisonSamplerFilter;
            result.comparisonFunction = state.lastComparisonFunction;
            result.packetReferenceMatchesPopulated =
                state.lastPacketReferenceMatchesPopulated;
            result.receiverBias = state.receiverBias;
            result.eyeOriginShadowCoordinate =
                state.eyeOriginShadowCoordinate;
        }
        result.firstReportQueued = firstReportQueued.load(
            std::memory_order_acquire);
        result.firstReportCompleted = firstReportCompleted.load(
            std::memory_order_acquire);
        result.predecessorCaptures = predecessorCaptures.load(
            std::memory_order_relaxed);
        result.bindingAttempts = bindingAttempts.load(
            std::memory_order_relaxed);
        result.successfulBindings = successfulBindings.load(
            std::memory_order_relaxed);
        result.fallbackDraws = fallbackDraws.load(
            std::memory_order_relaxed);
        result.restoreCount = restoreCount.load(std::memory_order_relaxed);
        return result;
    }
}
