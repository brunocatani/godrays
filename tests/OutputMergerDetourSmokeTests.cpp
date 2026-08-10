#include <MinHook.h>
#include <Windows.h>
#include <d3d11.h>
#include <wrl/client.h>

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

    OutputMergerSetRenderTargets originalOutputMergerSetRenderTargets{};
    ID3D11DepthStencilView* expectedDepthView{};
    std::atomic_uint64_t interceptedCalls{};
    std::atomic_bool expectedDepthObserved{};

    void STDMETHODCALLTYPE hookOutputMergerSetRenderTargets(
        ID3D11DeviceContext* context,
        UINT renderTargetCount,
        ID3D11RenderTargetView* const* renderTargetViews,
        ID3D11DepthStencilView* depthStencilView) noexcept
    {
        interceptedCalls.fetch_add(1, std::memory_order_relaxed);
        if (depthStencilView == expectedDepthView) {
            expectedDepthObserved.store(true, std::memory_order_release);
        }
        originalOutputMergerSetRenderTargets(
            context,
            renderTargetCount,
            renderTargetViews,
            depthStencilView);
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
    ComPtr<ID3D11DeviceContext> context;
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
        context.GetAddressOf());
    if (FAILED(createResult) || !device || !context) {
        return fail("D3D11 WARP device creation failed");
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

    auto** contextVtable = *reinterpret_cast<void***>(context.Get());
    auto* target =
        contextVtable[outputMergerSetRenderTargetsVtableIndex];
    if (!belongsToD3D11(target)) {
        return fail("live OMSetRenderTargets method is not owned by d3d11.dll");
    }

    auto status = MH_Initialize();
    if (status != MH_OK) {
        return fail("MinHook initialization failed");
    }

    void* trampoline{};
    status = MH_CreateHook(
        target,
        reinterpret_cast<void*>(&hookOutputMergerSetRenderTargets),
        &trampoline);
    if (status != MH_OK || !trampoline) {
        (void)MH_Uninitialize();
        return fail("OMSetRenderTargets detour creation failed");
    }
    originalOutputMergerSetRenderTargets =
        reinterpret_cast<OutputMergerSetRenderTargets>(trampoline);
    expectedDepthView = depthView.Get();

    status = MH_QueueEnableHook(target);
    if (status == MH_OK) {
        status = MH_ApplyQueued();
    }
    if (status != MH_OK) {
        (void)MH_RemoveHook(target);
        (void)MH_Uninitialize();
        return fail("OMSetRenderTargets detour activation failed");
    }

    context->OMSetRenderTargets(0, nullptr, depthView.Get());
    context->OMSetRenderTargets(0, nullptr, nullptr);
    const auto intercepted =
        interceptedCalls.load(std::memory_order_relaxed) >= 2 &&
        expectedDepthObserved.load(std::memory_order_acquire);

    const auto disableStatus = MH_DisableHook(target);
    const auto removeStatus = MH_RemoveHook(target);
    const auto uninitializeStatus = MH_Uninitialize();
    if (!intercepted) {
        return fail("detoured calls did not observe the expected DSV");
    }
    if (disableStatus != MH_OK || removeStatus != MH_OK ||
        uninitializeStatus != MH_OK) {
        return fail("detour cleanup failed");
    }
    return EXIT_SUCCESS;
}
