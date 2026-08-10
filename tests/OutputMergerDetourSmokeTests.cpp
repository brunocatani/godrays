#include <MinHook.h>
#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <iostream>

namespace
{
    constexpr std::size_t outputMergerSetRenderTargetsVtableIndex = 33;

    using OutputMergerSetRenderTargets = void(STDMETHODCALLTYPE*)(
        ID3D11DeviceContext*,
        UINT,
        ID3D11RenderTargetView* const*,
        ID3D11DepthStencilView*);
    using Microsoft::WRL::ComPtr;

    struct Detour
    {
        void* target{};
        OutputMergerSetRenderTargets original{};
        bool created{};
    };

    std::array<Detour, 2> detours{};
    std::size_t detourCount{};
    ID3D11DepthStencilView* expectedDepthView{};
    std::array<std::atomic_uint64_t, 2> interceptedCalls{};
    std::array<std::atomic_bool, 2> expectedDepthObserved{};

    [[nodiscard]] void* targetFor(ID3D11DeviceContext* context) noexcept
    {
        if (!context) {
            return nullptr;
        }
        auto** vtable = *reinterpret_cast<void***>(context);
        return vtable[outputMergerSetRenderTargetsVtableIndex];
    }

    [[nodiscard]] OutputMergerSetRenderTargets originalFor(
        ID3D11DeviceContext* context) noexcept
    {
        auto* target = targetFor(context);
        for (std::size_t index = 0; index < detourCount; ++index) {
            if (detours[index].target == target) {
                return detours[index].original;
            }
        }
        return nullptr;
    }

    void STDMETHODCALLTYPE hookOutputMergerSetRenderTargets(
        ID3D11DeviceContext* context,
        UINT renderTargetCount,
        ID3D11RenderTargetView* const* renderTargetViews,
        ID3D11DepthStencilView* depthStencilView) noexcept
    {
        const auto type = context->GetType();
        if (type == D3D11_DEVICE_CONTEXT_IMMEDIATE ||
            type == D3D11_DEVICE_CONTEXT_DEFERRED) {
            const auto index = static_cast<std::size_t>(type);
            interceptedCalls[index].fetch_add(1, std::memory_order_relaxed);
            if (depthStencilView == expectedDepthView) {
                expectedDepthObserved[index].store(
                    true,
                    std::memory_order_release);
            }
        }
        if (const auto original = originalFor(context)) {
            original(
                context,
                renderTargetCount,
                renderTargetViews,
                depthStencilView);
        }
    }

    [[nodiscard]] bool belongsToD3D11(const void* address) noexcept
    {
        HMODULE owner{};
        return address &&
            GetModuleHandleExA(
                GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                    GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                reinterpret_cast<LPCSTR>(address),
                &owner) != FALSE &&
            owner == GetModuleHandleW(L"d3d11.dll");
    }

    int fail(const char* message)
    {
        std::cerr << "FAILED: " << message << '\n';
        return EXIT_FAILURE;
    }
}

int main()
{
    ComPtr<ID3D11Device> device;
    ComPtr<ID3D11DeviceContext> immediateContext;
    D3D_FEATURE_LEVEL featureLevel{};
    const auto createResult = D3D11CreateDevice(
        nullptr,
        D3D_DRIVER_TYPE_WARP,
        nullptr,
        0,
        nullptr,
        0,
        D3D11_SDK_VERSION,
        device.GetAddressOf(),
        &featureLevel,
        immediateContext.GetAddressOf());
    if (FAILED(createResult) || !device || !immediateContext) {
        return fail("D3D11 WARP device creation failed");
    }

    ComPtr<ID3D11DeviceContext> deferredContext;
    if (FAILED(device->CreateDeferredContext(
            0,
            deferredContext.GetAddressOf())) ||
        !deferredContext) {
        return fail("D3D11 deferred-context creation failed");
    }

    D3D11_TEXTURE2D_DESC textureDescription{};
    textureDescription.Width = 64;
    textureDescription.Height = 64;
    textureDescription.MipLevels = 1;
    textureDescription.ArraySize = 1;
    textureDescription.Format = DXGI_FORMAT_R24G8_TYPELESS;
    textureDescription.SampleDesc.Count = 1;
    textureDescription.Usage = D3D11_USAGE_DEFAULT;
    textureDescription.BindFlags =
        D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
    ComPtr<ID3D11Texture2D> texture;
    if (FAILED(device->CreateTexture2D(
            &textureDescription,
            nullptr,
            texture.GetAddressOf())) ||
        !texture) {
        return fail("depth texture creation failed");
    }

    D3D11_DEPTH_STENCIL_VIEW_DESC viewDescription{};
    viewDescription.Format = DXGI_FORMAT_D24_UNORM_S8_UINT;
    viewDescription.ViewDimension = D3D11_DSV_DIMENSION_TEXTURE2D;
    ComPtr<ID3D11DepthStencilView> depthView;
    if (FAILED(device->CreateDepthStencilView(
            texture.Get(),
            &viewDescription,
            depthView.GetAddressOf())) ||
        !depthView) {
        return fail("depth-stencil view creation failed");
    }

    const std::array<ID3D11DeviceContext*, 2> contexts{
        immediateContext.Get(),
        deferredContext.Get()
    };
    for (auto* context : contexts) {
        auto* target = targetFor(context);
        if (!belongsToD3D11(target)) {
            return fail("live OMSetRenderTargets method is not owned by d3d11.dll");
        }
        bool duplicate{};
        for (std::size_t index = 0; index < detourCount; ++index) {
            duplicate = duplicate || detours[index].target == target;
        }
        if (!duplicate) {
            if (detourCount >= detours.size()) {
                return fail("too many D3D11 OMSetRenderTargets implementations");
            }
            detours[detourCount++].target = target;
        }
    }

    auto status = MH_Initialize();
    if (status != MH_OK) {
        return fail("MinHook initialization failed");
    }

    for (std::size_t index = 0; index < detourCount; ++index) {
        void* trampoline{};
        status = MH_CreateHook(
            detours[index].target,
            reinterpret_cast<void*>(&hookOutputMergerSetRenderTargets),
            &trampoline);
        if (status != MH_OK || !trampoline) {
            (void)MH_Uninitialize();
            return fail("OMSetRenderTargets detour creation failed");
        }
        detours[index].original =
            reinterpret_cast<OutputMergerSetRenderTargets>(trampoline);
        detours[index].created = true;
    }
    for (std::size_t index = 0;
         index < detourCount && status == MH_OK;
         ++index) {
        status = MH_QueueEnableHook(detours[index].target);
    }
    if (status == MH_OK) {
        status = MH_ApplyQueued();
    }
    if (status != MH_OK) {
        for (std::size_t index = 0; index < detourCount; ++index) {
            if (detours[index].created) {
                (void)MH_RemoveHook(detours[index].target);
            }
        }
        (void)MH_Uninitialize();
        return fail("OMSetRenderTargets detour activation failed");
    }

    expectedDepthView = depthView.Get();
    immediateContext->OMSetRenderTargets(0, nullptr, depthView.Get());
    immediateContext->OMSetRenderTargets(0, nullptr, nullptr);
    deferredContext->OMSetRenderTargets(0, nullptr, depthView.Get());
    deferredContext->OMSetRenderTargets(0, nullptr, nullptr);

    const auto intercepted =
        interceptedCalls[D3D11_DEVICE_CONTEXT_IMMEDIATE].load(
            std::memory_order_relaxed) >= 2 &&
        interceptedCalls[D3D11_DEVICE_CONTEXT_DEFERRED].load(
            std::memory_order_relaxed) >= 2 &&
        expectedDepthObserved[D3D11_DEVICE_CONTEXT_IMMEDIATE].load(
            std::memory_order_acquire) &&
        expectedDepthObserved[D3D11_DEVICE_CONTEXT_DEFERRED].load(
            std::memory_order_acquire);

    bool cleanupSucceeded = true;
    for (std::size_t remaining = detourCount; remaining > 0; --remaining) {
        const auto index = remaining - 1;
        cleanupSucceeded =
            MH_DisableHook(detours[index].target) == MH_OK &&
            MH_RemoveHook(detours[index].target) == MH_OK &&
            cleanupSucceeded;
    }
    cleanupSucceeded = MH_Uninitialize() == MH_OK && cleanupSucceeded;
    if (!intercepted) {
        return fail("detours did not observe the DSV on both context types");
    }
    if (!cleanupSucceeded) {
        return fail("detour cleanup failed");
    }
    return EXIT_SUCCESS;
}
