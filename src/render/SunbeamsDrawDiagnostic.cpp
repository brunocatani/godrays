#include "PCH.h"

#include "render/SunbeamsDrawDiagnostic.h"

#include "render/DepthResourceDiagnostic.h"
#include "render/StereoCamera.h"
#include "render/SunbeamsStereoFix.h"
#include "support/Logger.h"

#include <array>
#include <atomic>

#include <d3d11.h>
#include <wrl/client.h>

namespace godrays::render
{
    namespace
    {
        using Microsoft::WRL::ComPtr;

        constexpr std::size_t shaderResourceSlots = 16;
        constexpr std::size_t constantBufferSlots = 14;
        constexpr std::size_t samplerSlots = 4;
        constexpr std::size_t renderTargetSlots = 4;
        constexpr std::size_t viewportSlots = 4;

        struct TextureSnapshot
        {
            bool bound{};
            bool texture2D{};
            std::uintptr_t view{};
            std::uintptr_t resource{};
            std::uint32_t viewFormat{};
            std::uint32_t viewDimension{};
            std::uint32_t resourceDimension{};
            std::uint32_t width{};
            std::uint32_t height{};
            std::uint32_t mipLevels{};
            std::uint32_t arraySize{};
            std::uint32_t resourceFormat{};
            std::uint32_t sampleCount{};
            std::uint32_t bindFlags{};
            std::uint32_t miscFlags{};
        };

        struct BufferSnapshot
        {
            bool bound{};
            std::uintptr_t buffer{};
            std::uint32_t byteWidth{};
            std::uint32_t usage{};
            std::uint32_t bindFlags{};
            std::uint32_t cpuAccessFlags{};
            std::uint32_t miscFlags{};
            std::uint32_t structureStride{};
        };

        struct SamplerSnapshot
        {
            bool bound{};
            std::uintptr_t sampler{};
            std::uint32_t filter{};
            std::uint32_t addressU{};
            std::uint32_t addressV{};
            std::uint32_t addressW{};
            std::uint32_t comparison{};
        };

        struct ViewportSnapshot
        {
            float topLeftX{};
            float topLeftY{};
            float width{};
            float height{};
            float minimumDepth{};
            float maximumDepth{};
        };

        struct ExactDrawSnapshot
        {
            SunbeamsDrawMethod method{};
            std::uintptr_t context{};
            std::uintptr_t pixelShader{};
            std::uint32_t shaderResourceMask{};
            std::uint32_t constantBufferMask{};
            std::uint32_t samplerMask{};
            std::uint32_t renderTargetMask{};
            std::array<TextureSnapshot, shaderResourceSlots>
                shaderResources{};
            std::array<BufferSnapshot, constantBufferSlots>
                constantBuffers{};
            std::array<SamplerSnapshot, samplerSlots> samplers{};
            std::array<TextureSnapshot, renderTargetSlots> renderTargets{};
            TextureSnapshot depthStencil{};
            std::array<ViewportSnapshot, viewportSlots> viewports{};
            std::uint32_t viewportCount{};
            CurrentSceneDepthObservation currentDepth{};
            bool stereoCameraValid{};
            float stereoMatrixD0EyeDifference{};
            std::array<float, 2> stereoDeterminant{};
        };

        struct PredecessorTransitionSnapshot
        {
            std::uintptr_t context{};
            std::uintptr_t previousPixelShader{};
            std::uintptr_t nextPixelShader{};
            std::uint32_t shaderResourceMask{};
            std::uint32_t renderTargetMask{};
            std::array<TextureSnapshot, shaderResourceSlots>
                shaderResources{};
            std::array<TextureSnapshot, renderTargetSlots> renderTargets{};
            TextureSnapshot depthStencil{};
            std::array<ViewportSnapshot, viewportSlots> viewports{};
            std::uint32_t viewportCount{};
        };

        std::atomic<ID3D11DeviceContext*> activeContext{};
        std::atomic<bool> predecessorCaptureStarted{};
        std::atomic<bool> predecessorCaptureCompleted{};
        std::atomic<bool> captureAttempted{};
        std::atomic<bool> captureStarted{};
        std::atomic<bool> captureCompleted{};
        std::atomic<bool> reportQueued{};
        std::atomic<bool> reportCompleted{};
        std::atomic<std::uint64_t> bindings{};
        std::atomic<std::uint64_t> exactBindings{};
        std::atomic<std::uint64_t> qualifyingDraws{};
        std::atomic<std::uint64_t> reportQueueFailures{};
        PredecessorTransitionSnapshot predecessorTransition{};
        ExactDrawSnapshot exactDraw{};

        [[nodiscard]] const char* drawMethodName(
            const SunbeamsDrawMethod method) noexcept
        {
            switch (method) {
            case SunbeamsDrawMethod::drawIndexed:
                return "DrawIndexed";
            case SunbeamsDrawMethod::draw:
                return "Draw";
            case SunbeamsDrawMethod::drawIndexedInstanced:
                return "DrawIndexedInstanced";
            case SunbeamsDrawMethod::drawInstanced:
                return "DrawInstanced";
            }
            return "Unknown";
        }

        void describeResource(
            ID3D11Resource* resource,
            TextureSnapshot& output) noexcept
        {
            if (!resource) {
                return;
            }
            output.resource = reinterpret_cast<std::uintptr_t>(resource);
            D3D11_RESOURCE_DIMENSION dimension{};
            resource->GetType(&dimension);
            output.resourceDimension = static_cast<std::uint32_t>(
                dimension);
            if (dimension != D3D11_RESOURCE_DIMENSION_TEXTURE2D) {
                return;
            }

            ComPtr<ID3D11Texture2D> texture;
            if (FAILED(resource->QueryInterface(
                    IID_PPV_ARGS(texture.GetAddressOf()))) ||
                !texture) {
                return;
            }
            D3D11_TEXTURE2D_DESC description{};
            texture->GetDesc(&description);
            output.texture2D = true;
            output.width = description.Width;
            output.height = description.Height;
            output.mipLevels = description.MipLevels;
            output.arraySize = description.ArraySize;
            output.resourceFormat = static_cast<std::uint32_t>(
                description.Format);
            output.sampleCount = description.SampleDesc.Count;
            output.bindFlags = description.BindFlags;
            output.miscFlags = description.MiscFlags;
        }

        void describeShaderResource(
            ID3D11ShaderResourceView* view,
            TextureSnapshot& output) noexcept
        {
            if (!view) {
                return;
            }
            output.bound = true;
            output.view = reinterpret_cast<std::uintptr_t>(view);
            D3D11_SHADER_RESOURCE_VIEW_DESC description{};
            view->GetDesc(&description);
            output.viewFormat = static_cast<std::uint32_t>(
                description.Format);
            output.viewDimension = static_cast<std::uint32_t>(
                description.ViewDimension);
            ComPtr<ID3D11Resource> resource;
            view->GetResource(resource.GetAddressOf());
            describeResource(resource.Get(), output);
        }

        void describeRenderTarget(
            ID3D11RenderTargetView* view,
            TextureSnapshot& output) noexcept
        {
            if (!view) {
                return;
            }
            output.bound = true;
            output.view = reinterpret_cast<std::uintptr_t>(view);
            D3D11_RENDER_TARGET_VIEW_DESC description{};
            view->GetDesc(&description);
            output.viewFormat = static_cast<std::uint32_t>(
                description.Format);
            output.viewDimension = static_cast<std::uint32_t>(
                description.ViewDimension);
            ComPtr<ID3D11Resource> resource;
            view->GetResource(resource.GetAddressOf());
            describeResource(resource.Get(), output);
        }

        void describeDepthStencil(
            ID3D11DepthStencilView* view,
            TextureSnapshot& output) noexcept
        {
            if (!view) {
                return;
            }
            output.bound = true;
            output.view = reinterpret_cast<std::uintptr_t>(view);
            D3D11_DEPTH_STENCIL_VIEW_DESC description{};
            view->GetDesc(&description);
            output.viewFormat = static_cast<std::uint32_t>(
                description.Format);
            output.viewDimension = static_cast<std::uint32_t>(
                description.ViewDimension);
            ComPtr<ID3D11Resource> resource;
            view->GetResource(resource.GetAddressOf());
            describeResource(resource.Get(), output);
        }

        void captureShaderResources(
            ID3D11DeviceContext* context,
            std::array<TextureSnapshot, shaderResourceSlots>& output,
            std::uint32_t& mask) noexcept
        {
            std::array<ID3D11ShaderResourceView*, shaderResourceSlots>
                rawResources{};
            context->PSGetShaderResources(
                0,
                static_cast<UINT>(rawResources.size()),
                rawResources.data());
            for (std::size_t slot = 0;
                 slot < rawResources.size();
                 ++slot) {
                ComPtr<ID3D11ShaderResourceView> resource;
                resource.Attach(rawResources[slot]);
                describeShaderResource(resource.Get(), output[slot]);
                if (resource) {
                    mask |= 1u << slot;
                }
            }
        }

        void captureRenderTargets(
            ID3D11DeviceContext* context,
            std::array<TextureSnapshot, renderTargetSlots>& output,
            std::uint32_t& mask,
            TextureSnapshot& depthStencil) noexcept
        {
            std::array<ID3D11RenderTargetView*, renderTargetSlots>
                rawTargets{};
            ID3D11DepthStencilView* rawDepth{};
            context->OMGetRenderTargets(
                static_cast<UINT>(rawTargets.size()),
                rawTargets.data(),
                &rawDepth);
            for (std::size_t slot = 0; slot < rawTargets.size(); ++slot) {
                ComPtr<ID3D11RenderTargetView> target;
                target.Attach(rawTargets[slot]);
                describeRenderTarget(target.Get(), output[slot]);
                if (target) {
                    mask |= 1u << slot;
                }
            }
            ComPtr<ID3D11DepthStencilView> depth;
            depth.Attach(rawDepth);
            describeDepthStencil(depth.Get(), depthStencil);
        }

        void captureViewports(
            ID3D11DeviceContext* context,
            std::array<ViewportSnapshot, viewportSlots>& output,
            std::uint32_t& outputCount) noexcept
        {
            std::array<D3D11_VIEWPORT, viewportSlots> viewports{};
            UINT viewportCount = static_cast<UINT>(viewports.size());
            context->RSGetViewports(&viewportCount, viewports.data());
            outputCount = (std::min)(
                viewportCount,
                static_cast<UINT>(output.size()));
            for (std::size_t index = 0; index < outputCount; ++index) {
                output[index] = {
                    viewports[index].TopLeftX,
                    viewports[index].TopLeftY,
                    viewports[index].Width,
                    viewports[index].Height,
                    viewports[index].MinDepth,
                    viewports[index].MaxDepth
                };
            }
        }

        [[nodiscard]] std::int32_t matchingResourceSlot(
            const std::array<TextureSnapshot, renderTargetSlots>& candidates,
            const std::uintptr_t resource) noexcept
        {
            if (resource == 0) {
                return -1;
            }
            for (std::size_t slot = 0; slot < candidates.size(); ++slot) {
                if (candidates[slot].resource == resource) {
                    return static_cast<std::int32_t>(slot);
                }
            }
            return -1;
        }

        [[nodiscard]] std::int32_t matchingResourceSlot(
            const std::array<TextureSnapshot, shaderResourceSlots>& candidates,
            const std::uintptr_t resource) noexcept
        {
            if (resource == 0) {
                return -1;
            }
            for (std::size_t slot = 0; slot < candidates.size(); ++slot) {
                if (candidates[slot].resource == resource) {
                    return static_cast<std::int32_t>(slot);
                }
            }
            return -1;
        }

        DWORD WINAPI reportExactSunbeamsDraw(void*) noexcept
        {
            const auto predecessorCaptured =
                predecessorCaptureCompleted.load(std::memory_order_acquire);
            const auto finalDepthIntermediate =
                exactDraw.shaderResources[1].resource;
            const auto predecessorOutputMatch = predecessorCaptured ?
                matchingResourceSlot(
                    predecessorTransition.renderTargets,
                    finalDepthIntermediate) :
                -1;
            const auto predecessorInputMatch = predecessorCaptured ?
                matchingResourceSlot(
                    predecessorTransition.shaderResources,
                    finalDepthIntermediate) :
                -1;
            logging::info(
                "Retained Sunbeams predecessor transition: captured={}, context=0x{:X}, previousShader=0x{:X}, nextShader=0x{:X}, srvMask=0x{:04X}, rtMask=0x{:X}, viewports={}, finalT1Resource=0x{:X}, outputMatchRT={}, inputMatchSRV={}.",
                predecessorCaptured,
                predecessorTransition.context,
                predecessorTransition.previousPixelShader,
                predecessorTransition.nextPixelShader,
                predecessorTransition.shaderResourceMask,
                predecessorTransition.renderTargetMask,
                predecessorTransition.viewportCount,
                finalDepthIntermediate,
                predecessorOutputMatch,
                predecessorInputMatch);
            if (predecessorCaptured) {
                for (std::size_t slot = 0;
                     slot < predecessorTransition.shaderResources.size();
                     ++slot) {
                    const auto& resource =
                        predecessorTransition.shaderResources[slot];
                    if (!resource.bound) {
                        continue;
                    }
                    logging::info(
                        "Retained Sunbeams predecessor PS SRV t{}: view=0x{:X}, viewFormat={}, viewDimension={}, resource=0x{:X}, resourceDimension={}, texture2D={}, size={}x{}, mips={}, array={}, resourceFormat={}, samples={}, bind=0x{:X}, misc=0x{:X}.",
                        slot,
                        resource.view,
                        resource.viewFormat,
                        resource.viewDimension,
                        resource.resource,
                        resource.resourceDimension,
                        resource.texture2D,
                        resource.width,
                        resource.height,
                        resource.mipLevels,
                        resource.arraySize,
                        resource.resourceFormat,
                        resource.sampleCount,
                        resource.bindFlags,
                        resource.miscFlags);
                }
                for (std::size_t slot = 0;
                     slot < predecessorTransition.renderTargets.size();
                     ++slot) {
                    const auto& target =
                        predecessorTransition.renderTargets[slot];
                    if (!target.bound) {
                        continue;
                    }
                    logging::info(
                        "Retained Sunbeams predecessor OM RT{}: view=0x{:X}, viewFormat={}, viewDimension={}, resource=0x{:X}, texture2D={}, size={}x{}, resourceFormat={}, samples={}, bind=0x{:X}.",
                        slot,
                        target.view,
                        target.viewFormat,
                        target.viewDimension,
                        target.resource,
                        target.texture2D,
                        target.width,
                        target.height,
                        target.resourceFormat,
                        target.sampleCount,
                        target.bindFlags);
                }
                if (predecessorTransition.depthStencil.bound) {
                    const auto& depth = predecessorTransition.depthStencil;
                    logging::info(
                        "Retained Sunbeams predecessor OM depth: view=0x{:X}, viewFormat={}, viewDimension={}, resource=0x{:X}, texture2D={}, size={}x{}, resourceFormat={}, samples={}, bind=0x{:X}.",
                        depth.view,
                        depth.viewFormat,
                        depth.viewDimension,
                        depth.resource,
                        depth.texture2D,
                        depth.width,
                        depth.height,
                        depth.resourceFormat,
                        depth.sampleCount,
                        depth.bindFlags);
                }
                for (std::size_t index = 0;
                     index < predecessorTransition.viewportCount;
                     ++index) {
                    const auto& viewport =
                        predecessorTransition.viewports[index];
                    logging::info(
                        "Retained Sunbeams predecessor viewport {}: topLeft=[{},{}], size={}x{}, depth=[{},{}].",
                        index,
                        viewport.topLeftX,
                        viewport.topLeftY,
                        viewport.width,
                        viewport.height,
                        viewport.minimumDepth,
                        viewport.maximumDepth);
                }
            }
            logging::info(
                "Retained Sunbeams exact draw contract: method={}, context=0x{:X}, shader=0x{:X}, srvMask=0x{:04X}, cbMask=0x{:04X}, samplerMask=0x{:X}, rtMask=0x{:X}, viewports={}, currentDepth=[available={},epoch={},capturedEpoch={},view=0x{:X},{}x{},comparison={}], stereoCamera=[valid={},matrixD0EyeDifference={},determinants=[{},{}]].",
                drawMethodName(exactDraw.method),
                exactDraw.context,
                exactDraw.pixelShader,
                exactDraw.shaderResourceMask,
                exactDraw.constantBufferMask,
                exactDraw.samplerMask,
                exactDraw.renderTargetMask,
                exactDraw.viewportCount,
                exactDraw.currentDepth.available,
                exactDraw.currentDepth.currentEpoch,
                exactDraw.currentDepth.capturedEpoch,
                exactDraw.currentDepth.view,
                exactDraw.currentDepth.width,
                exactDraw.currentDepth.height,
                exactDraw.currentDepth.comparison,
                exactDraw.stereoCameraValid,
                exactDraw.stereoMatrixD0EyeDifference,
                exactDraw.stereoDeterminant[0],
                exactDraw.stereoDeterminant[1]);
            for (std::size_t slot = 0;
                 slot < exactDraw.shaderResources.size();
                 ++slot) {
                const auto& resource = exactDraw.shaderResources[slot];
                if (!resource.bound) {
                    continue;
                }
                logging::info(
                    "Retained Sunbeams PS SRV t{}: view=0x{:X}, viewFormat={}, viewDimension={}, resource=0x{:X}, resourceDimension={}, texture2D={}, size={}x{}, mips={}, array={}, resourceFormat={}, samples={}, bind=0x{:X}, misc=0x{:X}.",
                    slot,
                    resource.view,
                    resource.viewFormat,
                    resource.viewDimension,
                    resource.resource,
                    resource.resourceDimension,
                    resource.texture2D,
                    resource.width,
                    resource.height,
                    resource.mipLevels,
                    resource.arraySize,
                    resource.resourceFormat,
                    resource.sampleCount,
                    resource.bindFlags,
                    resource.miscFlags);
            }
            for (std::size_t slot = 0;
                 slot < exactDraw.constantBuffers.size();
                 ++slot) {
                const auto& buffer = exactDraw.constantBuffers[slot];
                if (!buffer.bound) {
                    continue;
                }
                logging::info(
                    "Retained Sunbeams PS constant buffer b{}: object=0x{:X}, bytes={}, usage={}, bind=0x{:X}, cpu=0x{:X}, misc=0x{:X}, stride={}.",
                    slot,
                    buffer.buffer,
                    buffer.byteWidth,
                    buffer.usage,
                    buffer.bindFlags,
                    buffer.cpuAccessFlags,
                    buffer.miscFlags,
                    buffer.structureStride);
            }
            for (std::size_t slot = 0;
                 slot < exactDraw.samplers.size();
                 ++slot) {
                const auto& sampler = exactDraw.samplers[slot];
                if (!sampler.bound) {
                    continue;
                }
                logging::info(
                    "Retained Sunbeams PS sampler s{}: object=0x{:X}, filter={}, address=[{},{},{}], comparison={}.",
                    slot,
                    sampler.sampler,
                    sampler.filter,
                    sampler.addressU,
                    sampler.addressV,
                    sampler.addressW,
                    sampler.comparison);
            }
            for (std::size_t slot = 0;
                 slot < exactDraw.renderTargets.size();
                 ++slot) {
                const auto& target = exactDraw.renderTargets[slot];
                if (!target.bound) {
                    continue;
                }
                logging::info(
                    "Retained Sunbeams OM RT{}: view=0x{:X}, viewFormat={}, viewDimension={}, resource=0x{:X}, texture2D={}, size={}x{}, resourceFormat={}, samples={}, bind=0x{:X}.",
                    slot,
                    target.view,
                    target.viewFormat,
                    target.viewDimension,
                    target.resource,
                    target.texture2D,
                    target.width,
                    target.height,
                    target.resourceFormat,
                    target.sampleCount,
                    target.bindFlags);
            }
            if (exactDraw.depthStencil.bound) {
                const auto& depth = exactDraw.depthStencil;
                logging::info(
                    "Retained Sunbeams OM depth: view=0x{:X}, viewFormat={}, viewDimension={}, resource=0x{:X}, texture2D={}, size={}x{}, resourceFormat={}, samples={}, bind=0x{:X}.",
                    depth.view,
                    depth.viewFormat,
                    depth.viewDimension,
                    depth.resource,
                    depth.texture2D,
                    depth.width,
                    depth.height,
                    depth.resourceFormat,
                    depth.sampleCount,
                    depth.bindFlags);
            }
            for (std::size_t index = 0;
                 index < exactDraw.viewportCount;
                 ++index) {
                const auto& viewport = exactDraw.viewports[index];
                logging::info(
                    "Retained Sunbeams viewport {}: topLeft=[{},{}], size={}x{}, depth=[{},{}].",
                    index,
                    viewport.topLeftX,
                    viewport.topLeftY,
                    viewport.width,
                    viewport.height,
                    viewport.minimumDepth,
                    viewport.maximumDepth);
            }
            reportCompleted.store(true, std::memory_order_release);
            return 0;
        }

        void queueExactSunbeamsDrawReport() noexcept
        {
            bool expected = false;
            if (!reportQueued.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel,
                    std::memory_order_relaxed)) {
                return;
            }
            if (!QueueUserWorkItem(
                    reportExactSunbeamsDraw,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                reportQueueFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                reportQueued.store(false, std::memory_order_release);
            }
        }

        [[nodiscard]] bool captureExactDraw(
            ID3D11DeviceContext* context,
            const SunbeamsDrawMethod method) noexcept
        {
            ComPtr<ID3D11PixelShader> pixelShader;
            context->PSGetShader(
                pixelShader.GetAddressOf(),
                nullptr,
                nullptr);
            if (!isSunbeamsStereoPixelShader(pixelShader.Get())) {
                return false;
            }

            ExactDrawSnapshot result;
            result.method = method;
            result.context = reinterpret_cast<std::uintptr_t>(context);
            result.pixelShader = reinterpret_cast<std::uintptr_t>(
                pixelShader.Get());

            captureShaderResources(
                context,
                result.shaderResources,
                result.shaderResourceMask);

            std::array<ID3D11Buffer*, constantBufferSlots> rawBuffers{};
            context->PSGetConstantBuffers(
                0,
                static_cast<UINT>(rawBuffers.size()),
                rawBuffers.data());
            for (std::size_t slot = 0; slot < rawBuffers.size(); ++slot) {
                ComPtr<ID3D11Buffer> buffer;
                buffer.Attach(rawBuffers[slot]);
                if (!buffer) {
                    continue;
                }
                result.constantBufferMask |= 1u << slot;
                auto& output = result.constantBuffers[slot];
                output.bound = true;
                output.buffer = reinterpret_cast<std::uintptr_t>(
                    buffer.Get());
                D3D11_BUFFER_DESC description{};
                buffer->GetDesc(&description);
                output.byteWidth = description.ByteWidth;
                output.usage = static_cast<std::uint32_t>(
                    description.Usage);
                output.bindFlags = description.BindFlags;
                output.cpuAccessFlags = description.CPUAccessFlags;
                output.miscFlags = description.MiscFlags;
                output.structureStride = description.StructureByteStride;
            }

            std::array<ID3D11SamplerState*, samplerSlots> rawSamplers{};
            context->PSGetSamplers(
                0,
                static_cast<UINT>(rawSamplers.size()),
                rawSamplers.data());
            for (std::size_t slot = 0;
                 slot < rawSamplers.size();
                 ++slot) {
                ComPtr<ID3D11SamplerState> sampler;
                sampler.Attach(rawSamplers[slot]);
                if (!sampler) {
                    continue;
                }
                result.samplerMask |= 1u << slot;
                auto& output = result.samplers[slot];
                output.bound = true;
                output.sampler = reinterpret_cast<std::uintptr_t>(
                    sampler.Get());
                D3D11_SAMPLER_DESC description{};
                sampler->GetDesc(&description);
                output.filter = static_cast<std::uint32_t>(
                    description.Filter);
                output.addressU = static_cast<std::uint32_t>(
                    description.AddressU);
                output.addressV = static_cast<std::uint32_t>(
                    description.AddressV);
                output.addressW = static_cast<std::uint32_t>(
                    description.AddressW);
                output.comparison = static_cast<std::uint32_t>(
                    description.ComparisonFunc);
            }

            captureRenderTargets(
                context,
                result.renderTargets,
                result.renderTargetMask,
                result.depthStencil);
            captureViewports(
                context,
                result.viewports,
                result.viewportCount);

            result.currentDepth = inspectCurrentSceneDepth();
            const auto camera = captureStereoCameraSnapshot();
            result.stereoCameraValid = camera.valid;
            result.stereoMatrixD0EyeDifference =
                camera.matrixD0EyeDifference;
            result.stereoDeterminant = camera.determinant;

            exactDraw = result;
            return true;
        }

        [[nodiscard]] bool capturePredecessorTransition(
            ID3D11DeviceContext* context,
            ID3D11PixelShader* nextShader) noexcept
        {
            ComPtr<ID3D11PixelShader> previousShader;
            context->PSGetShader(
                previousShader.GetAddressOf(),
                nullptr,
                nullptr);
            if (!previousShader || previousShader.Get() == nextShader) {
                return false;
            }

            PredecessorTransitionSnapshot result;
            result.context = reinterpret_cast<std::uintptr_t>(context);
            result.previousPixelShader = reinterpret_cast<std::uintptr_t>(
                previousShader.Get());
            result.nextPixelShader = reinterpret_cast<std::uintptr_t>(
                nextShader);
            captureShaderResources(
                context,
                result.shaderResources,
                result.shaderResourceMask);
            captureRenderTargets(
                context,
                result.renderTargets,
                result.renderTargetMask,
                result.depthStencil);
            captureViewports(
                context,
                result.viewports,
                result.viewportCount);
            predecessorTransition = result;
            return true;
        }
    }

    void observeSunbeamsPixelShaderTransition(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* nextShader) noexcept
    {
        if (!context || context->GetType() !=
                D3D11_DEVICE_CONTEXT_IMMEDIATE ||
            captureCompleted.load(std::memory_order_acquire) ||
            predecessorCaptureCompleted.load(std::memory_order_acquire) ||
            !isSunbeamsStereoPixelShader(nextShader)) {
            return;
        }
        bool expected = false;
        if (!predecessorCaptureStarted.compare_exchange_strong(
                expected,
                true,
                std::memory_order_acq_rel,
                std::memory_order_relaxed)) {
            return;
        }
        if (!capturePredecessorTransition(context, nextShader)) {
            predecessorCaptureStarted.store(false, std::memory_order_release);
            return;
        }
        predecessorCaptureCompleted.store(true, std::memory_order_release);
    }

    void observeSunbeamsPixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept
    {
        bindings.fetch_add(1, std::memory_order_relaxed);
        if (!context || captureCompleted.load(std::memory_order_acquire)) {
            return;
        }
        if (isSunbeamsStereoPixelShader(shader)) {
            exactBindings.fetch_add(1, std::memory_order_relaxed);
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

    void observeSunbeamsDraw(
        ID3D11DeviceContext* context,
        const SunbeamsDrawMethod method) noexcept
    {
        if (!context || captureCompleted.load(std::memory_order_acquire) ||
            activeContext.load(std::memory_order_acquire) != context) {
            return;
        }
        qualifyingDraws.fetch_add(1, std::memory_order_relaxed);
        bool expected = false;
        if (!captureStarted.compare_exchange_strong(
                expected,
                true,
                std::memory_order_acq_rel,
                std::memory_order_relaxed)) {
            return;
        }
        captureAttempted.store(true, std::memory_order_release);
        if (!captureExactDraw(context, method)) {
            captureStarted.store(false, std::memory_order_release);
            return;
        }
        captureCompleted.store(true, std::memory_order_release);
        queueExactSunbeamsDrawReport();
    }

    SunbeamsDrawDiagnosticSnapshot
        sunbeamsDrawDiagnosticSnapshot() noexcept
    {
        return {
            exactBindings.load(std::memory_order_acquire) != 0,
            captureAttempted.load(std::memory_order_acquire),
            captureCompleted.load(std::memory_order_acquire),
            reportQueued.load(std::memory_order_acquire),
            reportCompleted.load(std::memory_order_acquire),
            bindings.load(std::memory_order_relaxed),
            exactBindings.load(std::memory_order_relaxed),
            qualifyingDraws.load(std::memory_order_relaxed),
            reportQueueFailures.load(std::memory_order_relaxed)
        };
    }
}
