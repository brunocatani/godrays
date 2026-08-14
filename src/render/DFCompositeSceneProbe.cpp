#include "PCH.h"

#include "render/DFCompositeSceneProbe.h"

#include "render/DFCompositeSceneModel.h"
#include "render/GfsdkResourceProbe.h"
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
        constexpr std::size_t shaderRegistryCapacity = 128;
        constexpr std::size_t contextBindingCapacity = 8;
        constexpr std::uint32_t maximumAcquisitionAttempts = 512;

        struct RegisteredShader
        {
            ComPtr<ID3D11PixelShader> owner;
            ID3D11PixelShader* identity{};
            DFCompositeShaderBinding binding{};
        };

        struct ContextBinding
        {
            std::atomic<ID3D11DeviceContext*> context{};
            std::atomic_uint16_t environmentContractPlusOne{};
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
            std::atomic_bool sourceAccepted{};
            std::atomic_bool completed{};
            std::atomic_bool terminal{};
            std::atomic_bool registryOverflowLogged{};
            std::atomic_bool invalidSourceLogged{};
            std::mutex snapshotMutex;
            DFCompositeSceneProbeSnapshot acceptedSource{};
        };

        [[nodiscard]] SceneProbeState& sceneProbeState() noexcept
        {
            static SceneProbeState value;
            return value;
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
            const D3D11_TEXTURE2D_DESC& depth) noexcept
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
                depth.SampleDesc.Count == 1;
        }

        void updateCompletion(SceneProbeState& state) noexcept
        {
            const auto probe = gfsdkResourceProbeSnapshot();
            if (probe.sceneInputsCopied) {
                state.sourceAccepted.store(true, std::memory_order_release);
            }
            if (probe.completed) {
                state.completed.store(true, std::memory_order_release);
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
        const auto binding = bindingForShader(state, shader);
        const auto contract = binding.isDFComposite ?
            binding.environmentContractPlusOne :
            std::uint16_t{};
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
        state.qualifyingDraws.fetch_add(1, std::memory_order_relaxed);

        if (state.sourceAccepted.load(std::memory_order_acquire)) {
            (void)runGfsdkResourceProbeOnRendererThread(
                context,
                nullptr,
                nullptr,
                0);
            updateCompletion(state);
            return;
        }

        const auto attempt = state.acquisitionAttempts.fetch_add(
            1,
            std::memory_order_relaxed) + 1;
        if (attempt > maximumAcquisitionAttempts) {
            if (!state.terminal.exchange(true, std::memory_order_acq_rel)) {
                logging::warn(
                    "Exact DFComposite scene-input acquisition exhausted {} qualified draws without a valid packed t10/t7 pair; GFSDK remained fail-closed.",
                    maximumAcquisitionAttempts);
            }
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
        ComPtr<ID3D11Texture2D> colorTexture;
        ComPtr<ID3D11Texture2D> depthTexture;
        D3D11_SHADER_RESOURCE_VIEW_DESC colorViewDescription{};
        D3D11_SHADER_RESOURCE_VIEW_DESC depthViewDescription{};
        D3D11_TEXTURE2D_DESC colorDescription{};
        D3D11_TEXTURE2D_DESC depthDescription{};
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
            exactPackedSceneContract(
                colorViewDescription,
                colorDescription,
                depthViewDescription,
                depthDescription);
        if (!valid) {
            if (!state.invalidSourceLogged.exchange(
                    true,
                    std::memory_order_acq_rel)) {
                logging::info(
                    "Exact DFComposite environment draw observed before a compatible packed t10/t7 pair; acquisition remains armed for later draws.");
            }
            return;
        }

        {
            std::scoped_lock lock(state.snapshotMutex);
            state.acceptedSource.contractPlusOne = contract;
            state.acceptedSource.checksumPrefix = checksumPrefix(contract);
            state.acceptedSource.drawMethod = drawMethod;
            state.acceptedSource.colorViewFormat = colorViewDescription.Format;
            state.acceptedSource.colorWidth = colorDescription.Width;
            state.acceptedSource.colorHeight = colorDescription.Height;
            state.acceptedSource.colorTextureFormat = colorDescription.Format;
            state.acceptedSource.depthViewFormat = depthViewDescription.Format;
            state.acceptedSource.depthWidth = depthDescription.Width;
            state.acceptedSource.depthHeight = depthDescription.Height;
            state.acceptedSource.depthTextureFormat = depthDescription.Format;
        }

        (void)runGfsdkResourceProbeOnRendererThread(
            context,
            colorTexture.Get(),
            views[1].Get(),
            static_cast<std::uint64_t>(attempt));
        updateCompletion(state);
        if (state.sourceAccepted.load(std::memory_order_acquire)) {
            logging::info(
                "Accepted exact DFComposite[{:02}] {:08X} scene inputs after draw method {}: PS-t10={}x{}/fmt{}, PS-t7={}x{}/viewFmt{}/textureFmt{}. Both packed eyes were copied to plugin-owned resources; the game image was not modified.",
                contract,
                checksumPrefix(contract),
                drawMethod,
                colorDescription.Width,
                colorDescription.Height,
                static_cast<std::uint32_t>(colorDescription.Format),
                depthDescription.Width,
                depthDescription.Height,
                static_cast<std::uint32_t>(depthViewDescription.Format),
                static_cast<std::uint32_t>(depthDescription.Format));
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
