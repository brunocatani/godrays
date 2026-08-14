#include "PCH.h"

#include "render/DepthResourceDiagnostic.h"

#include "render/D3D11Bootstrap.h"
#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <array>

#include <d3d11.h>
#include <wrl/client.h>

namespace godrays::render
{
    namespace
    {
        constexpr std::uintptr_t commitGraphicsStateRva = 0x1D9B5D0;
        constexpr std::uintptr_t captureCallsiteRva = 0x1D8E84A;
        constexpr std::size_t callsitePrefixSize = 4;
        constexpr std::uint64_t maximumCaptureAttempts = 50000;

        constexpr std::array<std::uint8_t, 5> originalCaptureCall{
            0xE8, 0x81, 0xCD, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 19> commitGraphicsStatePrologue{
            0x88, 0x54, 0x24, 0x10,
            0x88, 0x4C, 0x24, 0x08,
            0x55, 0x56, 0x57, 0x41, 0x56, 0x41, 0x57,
            0x48, 0x83, 0xEC, 0x50
        };
        constexpr std::array<std::uint8_t, 13> captureCallsiteBoundary{
            0x33, 0xD2, 0x33, 0xC9,
            0xE8, 0x81, 0xCD, 0x00, 0x00,
            0x80, 0x7B, 0x2A, 0x00
        };

        using CommitGraphicsState = void (*)(std::uint8_t, std::uint8_t);
        using Microsoft::WRL::ComPtr;

        struct LiveDepthCapture
        {
            ComPtr<IUnknown> colorIdentity;
            ComPtr<IUnknown> depthIdentity;
            ComPtr<ID3D11ShaderResourceView> shaderResourceView;
            D3D11_TEXTURE2D_DESC depthDescription{};
            D3D11_DEPTH_STENCIL_VIEW_DESC viewDescription{};
            D3D11_COMPARISON_FUNC comparison =
                D3D11_COMPARISON_LESS_EQUAL;
            std::uint64_t frameEpoch{};
            std::uint32_t width{};
            std::uint32_t height{};
        };

        struct CachedDepthView
        {
            ComPtr<IUnknown> depthIdentity;
            ComPtr<ID3D11ShaderResourceView> shaderResourceView;
            DXGI_FORMAT format = DXGI_FORMAT_UNKNOWN;
        };

        std::mutex lifecycleMutex;
        std::mutex targetsMutex;
        std::mutex captureMutex;
        std::mutex qualificationMutex;
        std::atomic<bool> installed{};
        std::atomic<bool> captureRequested{};
        std::atomic<bool> qualified{};
        std::atomic<bool> timedOut{};
        std::atomic<std::uint64_t> hookInvocations{};
        std::atomic<std::uint64_t> captureAttempts{};
        std::atomic<std::uint64_t> matchingCaptures{};
        std::atomic<std::uint64_t> frameEpoch{ 1 };
        std::atomic<std::uint64_t> capturedEpoch{};
        std::uintptr_t commitTarget{};
        std::uintptr_t captureCallsite{};
        CommitGraphicsState originalCommit{};
        runtime::ExecutableCallPatch callPatch;
        std::array<ComPtr<IUnknown>, 3> submittedTargets{};
        LiveDepthCapture liveCapture;
        std::array<CachedDepthView, 3> cachedDepthViews{};
        DepthResourceDiagnosticSnapshot qualification{
            .shaderResourceResult = E_PENDING
        };

        [[nodiscard]] ComPtr<IUnknown> identity(IUnknown* value) noexcept
        {
            ComPtr<IUnknown> result;
            if (value) {
                (void)value->QueryInterface(
                    IID_PPV_ARGS(result.GetAddressOf()));
            }
            return result;
        }

        [[nodiscard]] bool knownSubmittedTarget(IUnknown* value) noexcept
        {
            if (!value) {
                return false;
            }
            std::scoped_lock lock(targetsMutex);
            return std::any_of(
                submittedTargets.begin(),
                submittedTargets.end(),
                [value](const auto& candidate) {
                    return candidate.Get() == value;
                });
        }

        [[nodiscard]] bool depthExtent(
            const D3D11_TEXTURE2D_DESC& texture,
            const D3D11_DEPTH_STENCIL_VIEW_DESC& view,
            std::uint32_t& width,
            std::uint32_t& height) noexcept
        {
            std::uint32_t mip{};
            switch (view.ViewDimension) {
            case D3D11_DSV_DIMENSION_TEXTURE2D:
                mip = view.Texture2D.MipSlice;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DARRAY:
                if (view.Texture2DArray.ArraySize != 1) {
                    return false;
                }
                mip = view.Texture2DArray.MipSlice;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMS:
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY:
                if (view.Texture2DMSArray.ArraySize != 1) {
                    return false;
                }
                break;
            default:
                return false;
            }
            if (mip >= texture.MipLevels || mip >= 32) {
                return false;
            }
            width = (std::max)(1u, texture.Width >> mip);
            height = (std::max)(1u, texture.Height >> mip);
            return true;
        }

        [[nodiscard]] DXGI_FORMAT shaderResourceFormat(
            DXGI_FORMAT textureFormat,
            DXGI_FORMAT viewFormat) noexcept
        {
            switch (viewFormat) {
            case DXGI_FORMAT_D16_UNORM:
                return DXGI_FORMAT_R16_UNORM;
            case DXGI_FORMAT_D24_UNORM_S8_UINT:
                return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            case DXGI_FORMAT_D32_FLOAT:
                return DXGI_FORMAT_R32_FLOAT;
            case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
                return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            default:
                break;
            }

            switch (textureFormat) {
            case DXGI_FORMAT_R16_TYPELESS:
                return DXGI_FORMAT_R16_UNORM;
            case DXGI_FORMAT_R24G8_TYPELESS:
                return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            case DXGI_FORMAT_R32_TYPELESS:
                return DXGI_FORMAT_R32_FLOAT;
            case DXGI_FORMAT_R32G8X24_TYPELESS:
                return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            default:
                return DXGI_FORMAT_UNKNOWN;
            }
        }

        [[nodiscard]] HRESULT createDepthShaderResourceView(
            ID3D11Device* device,
            ID3D11Texture2D* texture,
            const D3D11_TEXTURE2D_DESC& textureDescription,
            const D3D11_DEPTH_STENCIL_VIEW_DESC& viewDescription,
            DXGI_FORMAT format,
            ComPtr<ID3D11ShaderResourceView>& output) noexcept
        {
            if (!device || !texture || format == DXGI_FORMAT_UNKNOWN ||
                (textureDescription.BindFlags &
                    D3D11_BIND_SHADER_RESOURCE) == 0) {
                return E_NOINTERFACE;
            }

            D3D11_SHADER_RESOURCE_VIEW_DESC description{};
            description.Format = format;
            switch (viewDescription.ViewDimension) {
            case D3D11_DSV_DIMENSION_TEXTURE2D:
                description.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                description.Texture2D.MostDetailedMip =
                    viewDescription.Texture2D.MipSlice;
                description.Texture2D.MipLevels = 1;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMS:
                description.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DARRAY:
                if (viewDescription.Texture2DArray.ArraySize != 1) {
                    return E_INVALIDARG;
                }
                description.ViewDimension =
                    D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
                description.Texture2DArray.MostDetailedMip =
                    viewDescription.Texture2DArray.MipSlice;
                description.Texture2DArray.MipLevels = 1;
                description.Texture2DArray.FirstArraySlice =
                    viewDescription.Texture2DArray.FirstArraySlice;
                description.Texture2DArray.ArraySize = 1;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY:
                if (viewDescription.Texture2DMSArray.ArraySize != 1) {
                    return E_INVALIDARG;
                }
                description.ViewDimension =
                    D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY;
                description.Texture2DMSArray.FirstArraySlice =
                    viewDescription.Texture2DMSArray.FirstArraySlice;
                description.Texture2DMSArray.ArraySize = 1;
                break;
            default:
                return E_INVALIDARG;
            }
            return device->CreateShaderResourceView(
                texture,
                &description,
                output.GetAddressOf());
        }

        void captureBoundDepth() noexcept
        {
            if (!captureRequested.load(std::memory_order_acquire)) {
                return;
            }
            const auto epoch = frameEpoch.load(std::memory_order_acquire);
            if (capturedEpoch.load(std::memory_order_acquire) == epoch) {
                return;
            }
            const auto attempt = captureAttempts.fetch_add(
                1,
                std::memory_order_relaxed) + 1;
            if (!qualified.load(std::memory_order_acquire) &&
                attempt > maximumCaptureAttempts) {
                if (captureRequested.exchange(
                        false,
                        std::memory_order_acq_rel)) {
                    timedOut.store(true, std::memory_order_release);
                    {
                        std::scoped_lock lock(targetsMutex);
                        submittedTargets = {};
                    }
                    logging::warn(
                        "Depth resource diagnostic reached its bounded {}-attempt budget without a matching submitted-atlas RTV/DSV pair; capture is now disabled.",
                        maximumCaptureAttempts);
                }
                return;
            }

            auto* context = capturedD3D11Context();
            auto* device = capturedD3D11Device();
            if (!context || !device) {
                return;
            }

            ComPtr<ID3D11RenderTargetView> colorView;
            ComPtr<ID3D11DepthStencilView> depthView;
            context->OMGetRenderTargets(
                1,
                colorView.GetAddressOf(),
                depthView.GetAddressOf());
            if (!colorView || !depthView) {
                return;
            }

            ComPtr<ID3D11Resource> colorResource;
            colorView->GetResource(colorResource.GetAddressOf());
            ComPtr<ID3D11Texture2D> colorTexture;
            if (!colorResource || FAILED(colorResource.As(&colorTexture)) ||
                !colorTexture) {
                return;
            }
            const auto colorIdentity = identity(colorTexture.Get());
            if (!knownSubmittedTarget(colorIdentity.Get())) {
                return;
            }

            ComPtr<ID3D11Resource> depthResource;
            depthView->GetResource(depthResource.GetAddressOf());
            ComPtr<ID3D11Texture2D> depthTexture;
            if (!depthResource || FAILED(depthResource.As(&depthTexture)) ||
                !depthTexture) {
                return;
            }
            const auto depthIdentity = identity(depthTexture.Get());
            if (!depthIdentity) {
                return;
            }

            D3D11_TEXTURE2D_DESC colorDescription{};
            D3D11_TEXTURE2D_DESC depthDescription{};
            D3D11_DEPTH_STENCIL_VIEW_DESC viewDescription{};
            colorTexture->GetDesc(&colorDescription);
            depthTexture->GetDesc(&depthDescription);
            depthView->GetDesc(&viewDescription);
            std::uint32_t depthWidth{};
            std::uint32_t depthHeight{};
            if (!depthExtent(
                    depthDescription,
                    viewDescription,
                    depthWidth,
                    depthHeight) ||
                depthWidth != colorDescription.Width ||
                depthHeight != colorDescription.Height ||
                depthDescription.SampleDesc.Count !=
                    colorDescription.SampleDesc.Count ||
                depthDescription.SampleDesc.Quality !=
                    colorDescription.SampleDesc.Quality) {
                return;
            }

            ComPtr<ID3D11DepthStencilState> depthState;
            UINT stencilReference{};
            context->OMGetDepthStencilState(
                depthState.GetAddressOf(),
                &stencilReference);
            D3D11_DEPTH_STENCIL_DESC depthStateDescription{};
            if (depthState) {
                depthState->GetDesc(&depthStateDescription);
            }

            const auto srvFormat = shaderResourceFormat(
                depthDescription.Format,
                viewDescription.Format);
            ComPtr<ID3D11ShaderResourceView> shaderResourceView;
            HRESULT srvResult = S_OK;
            {
                std::scoped_lock lock(captureMutex);
                for (const auto& cached : cachedDepthViews) {
                    if (cached.depthIdentity.Get() ==
                            depthIdentity.Get() &&
                        cached.shaderResourceView &&
                        cached.format == srvFormat) {
                        shaderResourceView = cached.shaderResourceView;
                        break;
                    }
                }
            }
            if (!shaderResourceView) {
                srvResult = createDepthShaderResourceView(
                    device,
                    depthTexture.Get(),
                    depthDescription,
                    viewDescription,
                    srvFormat,
                    shaderResourceView);
            }
            if (FAILED(srvResult) || !shaderResourceView) {
                return;
            }

            {
                std::scoped_lock lock(captureMutex);
                if (!captureRequested.load(std::memory_order_acquire) ||
                    frameEpoch.load(std::memory_order_acquire) != epoch) {
                    return;
                }
                CachedDepthView cached{
                    .depthIdentity = depthIdentity,
                    .shaderResourceView = shaderResourceView,
                    .format = srvFormat
                };
                std::size_t existing = cachedDepthViews.size();
                for (std::size_t index = 0;
                     index < cachedDepthViews.size();
                     ++index) {
                    if (cachedDepthViews[index].depthIdentity.Get() ==
                        depthIdentity.Get()) {
                        existing = index;
                        break;
                    }
                }
                const auto last = (std::min)(
                    existing,
                    cachedDepthViews.size() - 1);
                for (std::size_t index = last; index > 0; --index) {
                    cachedDepthViews[index] =
                        std::move(cachedDepthViews[index - 1]);
                }
                cachedDepthViews[0] = std::move(cached);
                liveCapture = {
                    .colorIdentity = colorIdentity,
                    .depthIdentity = depthIdentity,
                    .shaderResourceView = shaderResourceView,
                    .depthDescription = depthDescription,
                    .viewDescription = viewDescription,
                    .comparison = depthStateDescription.DepthFunc,
                    .frameEpoch = epoch,
                    .width = depthWidth,
                    .height = depthHeight
                };
            }
            capturedEpoch.store(epoch, std::memory_order_release);

            DepthResourceDiagnosticSnapshot observed{
                .installed = installed.load(std::memory_order_acquire),
                .callOwned = callPatch.ownsCode(),
                .captureRequested = true,
                .qualified = true,
                .timedOut = false,
                .shaderResourceBound =
                    (depthDescription.BindFlags &
                        D3D11_BIND_SHADER_RESOURCE) != 0,
                .shaderResourceViewCreated =
                    SUCCEEDED(srvResult) && shaderResourceView,
                .commitTarget = commitTarget,
                .captureCallsite = captureCallsite,
                .hookInvocations = hookInvocations.load(
                    std::memory_order_relaxed),
                .captureAttempts = captureAttempts.load(
                    std::memory_order_relaxed),
                .matchingCaptures = matchingCaptures.load(
                    std::memory_order_relaxed) + 1,
                .colorWidth = colorDescription.Width,
                .colorHeight = colorDescription.Height,
                .colorFormat = static_cast<std::uint32_t>(
                    colorDescription.Format),
                .colorBindFlags = colorDescription.BindFlags,
                .depthWidth = depthWidth,
                .depthHeight = depthHeight,
                .depthFormat = static_cast<std::uint32_t>(
                    depthDescription.Format),
                .depthBindFlags = depthDescription.BindFlags,
                .depthSampleCount = depthDescription.SampleDesc.Count,
                .depthViewFormat = static_cast<std::uint32_t>(
                    viewDescription.Format),
                .depthViewDimension = static_cast<std::uint32_t>(
                    viewDescription.ViewDimension),
                .depthViewFlags = viewDescription.Flags,
                .depthComparison = static_cast<std::uint32_t>(
                    depthStateDescription.DepthFunc),
                .shaderResourceFormat = static_cast<std::uint32_t>(
                    srvFormat),
                .shaderResourceResult = srvResult
            };
            matchingCaptures.fetch_add(1, std::memory_order_relaxed);
            if (!qualified.exchange(true, std::memory_order_acq_rel)) {
                {
                    std::scoped_lock lock(qualificationMutex);
                    qualification = observed;
                }
                logging::info(
                    "Qualified submitted-atlas depth: color={}x{} format={} bind=0x{:X}; depth={}x{} format={} bind=0x{:X} samples={}; DSV format={} dimension={} flags=0x{:X}; depthEnable={} writeMask={} comparison={}; SRV format={} created={} result=0x{:08X}; attempts={}.",
                    observed.colorWidth,
                    observed.colorHeight,
                    observed.colorFormat,
                    observed.colorBindFlags,
                    observed.depthWidth,
                    observed.depthHeight,
                    observed.depthFormat,
                    observed.depthBindFlags,
                    observed.depthSampleCount,
                    observed.depthViewFormat,
                    observed.depthViewDimension,
                    observed.depthViewFlags,
                    depthStateDescription.DepthEnable != FALSE,
                    static_cast<std::uint32_t>(depthStateDescription.DepthWriteMask),
                    observed.depthComparison,
                    observed.shaderResourceFormat,
                    observed.shaderResourceViewCreated,
                    static_cast<std::uint32_t>(srvResult),
                    observed.captureAttempts);
            }
        }

        void hookCommitGraphicsState(
            std::uint8_t firstMode,
            std::uint8_t secondMode) noexcept
        {
            if (originalCommit) {
                originalCommit(firstMode, secondMode);
            }
            if (captureRequested.load(std::memory_order_acquire)) {
                hookInvocations.fetch_add(1, std::memory_order_relaxed);
                try {
                    captureBoundDepth();
                } catch (const std::exception& error) {
                    logging::error(
                        "Depth resource diagnostic contained a C++ exception: {}",
                        error.what());
                } catch (...) {
                    logging::error(
                        "Depth resource diagnostic contained an unknown C++ exception.");
                }
            }
        }
    }

    bool installDepthResourceDiagnostic() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        if (installed.load(std::memory_order_acquire)) {
            return true;
        }
        if (!REL::Module::IsVR() ||
            REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72) {
            return false;
        }

        try {
            const auto moduleBase = REL::Module::get().base();
            commitTarget = moduleBase + commitGraphicsStateRva;
            captureCallsite = moduleBase + captureCallsiteRva;
            const auto guarded =
                captureCallsite >= callsitePrefixSize &&
                runtime::matchesProcessBytes(
                    commitTarget,
                    commitGraphicsStatePrologue) &&
                runtime::matchesProcessBytes(
                    captureCallsite - callsitePrefixSize,
                    captureCallsiteBoundary) &&
                runtime::callTargets(captureCallsite, commitTarget);
            if (!guarded) {
                logging::critical(
                    "FO4VR depth-resource byte/target identity gate failed; no callsite was patched.");
                return false;
            }

            originalCommit = reinterpret_cast<CommitGraphicsState>(
                commitTarget);
            callPatch.configure(captureCallsite, originalCaptureCall);
            callPatch.markPotentiallyInstalled();
            const auto original = F4SE::GetTrampoline().write_call<5>(
                captureCallsite,
                hookCommitGraphicsState);
            const auto captured = callPatch.captureInstalledBytes();
            if (original != commitTarget || !captured) {
                const auto restored = callPatch.rollback();
                if (!restored) {
                    logging::critical(
                        "Depth-resource hook could not be rolled back; retaining DLL residency.");
                }
                return false;
            }

            captureRequested.store(true, std::memory_order_release);
            installed.store(true, std::memory_order_release);
            logging::info(
                "Installed guarded FO4VR post-commit depth-resource diagnostic: call=0x{:X}, original=0x{:X}.",
                captureCallsite,
                commitTarget);
            return true;
        } catch (const std::exception& error) {
            const auto restored = callPatch.rollback();
            logging::critical(
                "Depth-resource hook installation threw an exception (restored={}): {}",
                restored,
                error.what());
        } catch (...) {
            const auto restored = callPatch.rollback();
            logging::critical(
                "Depth-resource hook installation threw an unknown exception (restored={}).",
                restored);
        }
        return false;
    }

    bool ownsDepthResourceDiagnosticHook() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        return callPatch.ownsCode();
    }

    void noteSubmittedDepthTarget(ID3D11Texture2D* texture) noexcept
    {
        if (!captureRequested.load(std::memory_order_acquire)) {
            return;
        }
        auto value = identity(texture);
        if (!value) {
            return;
        }

        std::scoped_lock lock(targetsMutex);
        std::size_t existing = submittedTargets.size();
        for (std::size_t index = 0; index < submittedTargets.size(); ++index) {
            if (submittedTargets[index].Get() == value.Get()) {
                existing = index;
                break;
            }
        }
        if (existing == 0) {
            return;
        }
        const auto last = (std::min)(
            existing,
            submittedTargets.size() - 1);
        for (std::size_t index = last; index > 0; --index) {
            submittedTargets[index] = submittedTargets[index - 1];
        }
        submittedTargets[0] = std::move(value);
    }

    SceneDepthFrame acquireDepthForSubmittedTarget(
        ID3D11Texture2D* texture,
        const D3D11_TEXTURE2D_DESC& description) noexcept
    {
        SceneDepthFrame result;
        if (!captureRequested.load(std::memory_order_acquire) || !texture) {
            return result;
        }
        const auto colorIdentity = identity(texture);
        if (!colorIdentity) {
            return result;
        }

        const auto epoch = frameEpoch.load(std::memory_order_acquire);
        std::scoped_lock lock(captureMutex);
        if (liveCapture.frameEpoch != epoch ||
            liveCapture.colorIdentity.Get() != colorIdentity.Get() ||
            !liveCapture.shaderResourceView ||
            liveCapture.width != description.Width ||
            liveCapture.height != description.Height ||
            liveCapture.depthDescription.SampleDesc.Count !=
                description.SampleDesc.Count ||
            liveCapture.depthDescription.SampleDesc.Quality !=
                description.SampleDesc.Quality) {
            return result;
        }

        result.view = liveCapture.shaderResourceView;
        result.frameEpoch = liveCapture.frameEpoch;
        result.comparison = static_cast<std::uint32_t>(
            liveCapture.comparison);
        result.width = liveCapture.width;
        result.height = liveCapture.height;
        return result;
    }

    CurrentSceneDepthObservation inspectCurrentSceneDepth() noexcept
    {
        CurrentSceneDepthObservation result;
        if (!captureRequested.load(std::memory_order_acquire)) {
            return result;
        }

        result.currentEpoch = frameEpoch.load(std::memory_order_acquire);
        std::scoped_lock lock(captureMutex);
        result.capturedEpoch = liveCapture.frameEpoch;
        result.available = liveCapture.frameEpoch == result.currentEpoch &&
            liveCapture.shaderResourceView && liveCapture.width != 0 &&
            liveCapture.height != 0;
        if (!result.available) {
            return result;
        }
        result.view = reinterpret_cast<std::uintptr_t>(
            liveCapture.shaderResourceView.Get());
        result.comparison = static_cast<std::uint32_t>(
            liveCapture.comparison);
        result.width = liveCapture.width;
        result.height = liveCapture.height;
        return result;
    }

    void advanceDepthResourceFrame() noexcept
    {
        if (!captureRequested.load(std::memory_order_acquire)) {
            return;
        }
        std::scoped_lock lock(captureMutex);
        frameEpoch.fetch_add(1, std::memory_order_acq_rel);
        capturedEpoch.store(0, std::memory_order_release);
        liveCapture = {};
    }

    std::uint64_t currentDepthResourceFrameEpoch() noexcept
    {
        return frameEpoch.load(std::memory_order_acquire);
    }

    DepthResourceDiagnosticSnapshot depthResourceDiagnosticSnapshot() noexcept
    {
        DepthResourceDiagnosticSnapshot result;
        {
            std::scoped_lock lock(qualificationMutex);
            result = qualification;
        }
        std::scoped_lock lock(lifecycleMutex);
        result.installed = installed.load(std::memory_order_acquire);
        result.callOwned = callPatch.ownsCode();
        result.captureRequested = captureRequested.load(
            std::memory_order_acquire);
        result.qualified = qualified.load(std::memory_order_acquire);
        result.timedOut = timedOut.load(std::memory_order_acquire);
        result.commitTarget = commitTarget;
        result.captureCallsite = captureCallsite;
        result.hookInvocations = hookInvocations.load(
            std::memory_order_relaxed);
        result.captureAttempts = captureAttempts.load(
            std::memory_order_relaxed);
        result.matchingCaptures = matchingCaptures.load(
            std::memory_order_relaxed);
        return result;
    }
}
