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
    constexpr std::size_t pixelShaderSetSamplersVtableIndex = 10;

    using PixelShaderSetSamplers = void(STDMETHODCALLTYPE*)(
        ID3D11DeviceContext*,
        UINT,
        UINT,
        ID3D11SamplerState* const*);
    using Microsoft::WRL::ComPtr;

    struct Detour
    {
        void* target{};
        PixelShaderSetSamplers original{};
        bool created{};
    };

    std::array<Detour, 2> detours{};
    std::size_t detourCount{};
    ID3D11SamplerState* expectedSampler{};
    std::array<std::atomic_uint64_t, 2> interceptedCalls{};
    std::array<std::atomic_bool, 2> expectedSamplerObserved{};

    [[nodiscard]] void* targetFor(ID3D11DeviceContext* context) noexcept
    {
        if (!context) {
            return nullptr;
        }
        auto** vtable = *reinterpret_cast<void***>(context);
        return vtable[pixelShaderSetSamplersVtableIndex];
    }

    [[nodiscard]] PixelShaderSetSamplers originalFor(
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

    void STDMETHODCALLTYPE hookPixelShaderSetSamplers(
        ID3D11DeviceContext* context,
        UINT startSlot,
        UINT samplerCount,
        ID3D11SamplerState* const* samplers) noexcept
    {
        if (const auto original = originalFor(context)) {
            original(context, startSlot, samplerCount, samplers);
        }
        const auto type = context->GetType();
        if (type != D3D11_DEVICE_CONTEXT_IMMEDIATE &&
            type != D3D11_DEVICE_CONTEXT_DEFERRED) {
            return;
        }
        const auto index = static_cast<std::size_t>(type);
        interceptedCalls[index].fetch_add(1, std::memory_order_relaxed);
        if (samplers && startSlot <= 5 && startSlot + samplerCount > 5 &&
            samplers[5 - startSlot] == expectedSampler) {
            expectedSamplerObserved[index].store(
                true,
                std::memory_order_release);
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

    D3D11_SAMPLER_DESC samplerDescription{};
    samplerDescription.Filter = D3D11_FILTER_COMPARISON_MIN_MAG_LINEAR_MIP_POINT;
    samplerDescription.AddressU = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDescription.AddressV = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDescription.AddressW = D3D11_TEXTURE_ADDRESS_CLAMP;
    samplerDescription.ComparisonFunc = D3D11_COMPARISON_LESS_EQUAL;
    samplerDescription.MinLOD = 0.0f;
    samplerDescription.MaxLOD = D3D11_FLOAT32_MAX;
    ComPtr<ID3D11SamplerState> sampler;
    if (FAILED(device->CreateSamplerState(
            &samplerDescription,
            sampler.GetAddressOf())) ||
        !sampler) {
        return fail("comparison sampler creation failed");
    }

    const std::array<ID3D11DeviceContext*, 2> contexts{
        immediateContext.Get(),
        deferredContext.Get()
    };
    for (auto* context : contexts) {
        auto* target = targetFor(context);
        if (!belongsToD3D11(target)) {
            return fail("live PSSetSamplers method is not owned by d3d11.dll");
        }
        bool duplicate{};
        for (std::size_t index = 0; index < detourCount; ++index) {
            duplicate = duplicate || detours[index].target == target;
        }
        if (!duplicate) {
            if (detourCount >= detours.size()) {
                return fail("too many D3D11 PSSetSamplers implementations");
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
            reinterpret_cast<void*>(&hookPixelShaderSetSamplers),
            &trampoline);
        if (status != MH_OK || !trampoline) {
            (void)MH_Uninitialize();
            return fail("PSSetSamplers detour creation failed");
        }
        detours[index].original =
            reinterpret_cast<PixelShaderSetSamplers>(trampoline);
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
        return fail("PSSetSamplers detour activation failed");
    }

    expectedSampler = sampler.Get();
    ID3D11SamplerState* samplerArgument = sampler.Get();
    immediateContext->PSSetSamplers(5, 1, &samplerArgument);
    ComPtr<ID3D11SamplerState> immediateBoundSampler;
    immediateContext->PSGetSamplers(
        5,
        1,
        immediateBoundSampler.GetAddressOf());

    deferredContext->PSSetSamplers(5, 1, &samplerArgument);
    ComPtr<ID3D11CommandList> commandList;
    const auto finishResult = deferredContext->FinishCommandList(
        FALSE,
        commandList.GetAddressOf());
    ID3D11SamplerState* nullSampler{};
    immediateContext->PSSetSamplers(5, 1, &nullSampler);
    if (SUCCEEDED(finishResult) && commandList) {
        immediateContext->ExecuteCommandList(commandList.Get(), FALSE);
    }

    const auto intercepted =
        interceptedCalls[D3D11_DEVICE_CONTEXT_IMMEDIATE].load(
            std::memory_order_relaxed) >= 2 &&
        interceptedCalls[D3D11_DEVICE_CONTEXT_DEFERRED].load(
            std::memory_order_relaxed) >= 1 &&
        expectedSamplerObserved[D3D11_DEVICE_CONTEXT_IMMEDIATE].load(
            std::memory_order_acquire) &&
        expectedSamplerObserved[D3D11_DEVICE_CONTEXT_DEFERRED].load(
            std::memory_order_acquire);
    const auto forwarded = immediateBoundSampler.Get() == sampler.Get() &&
        SUCCEEDED(finishResult) && commandList;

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
        return fail("detours did not observe s5 on both context types");
    }
    if (!forwarded) {
        return fail("detours did not forward sampler state on both context types");
    }
    if (!cleanupSucceeded) {
        return fail("detour cleanup failed");
    }
    return EXIT_SUCCESS;
}
