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
    constexpr std::size_t drawIndexedVtableIndex = 12;
    constexpr std::size_t drawVtableIndex = 13;
    constexpr std::size_t drawIndexedInstancedVtableIndex = 20;
    constexpr std::size_t drawInstancedVtableIndex = 21;

    using DrawIndexed = void(STDMETHODCALLTYPE*)(
        ID3D11DeviceContext*, UINT, UINT, INT);
    using Draw = void(STDMETHODCALLTYPE*)(ID3D11DeviceContext*, UINT, UINT);
    using DrawIndexedInstanced = void(STDMETHODCALLTYPE*)(
        ID3D11DeviceContext*, UINT, UINT, UINT, INT, UINT);
    using DrawInstanced = void(STDMETHODCALLTYPE*)(
        ID3D11DeviceContext*, UINT, UINT, UINT, UINT);
    using Microsoft::WRL::ComPtr;

    template <class Function>
    struct Detour
    {
        void* target{};
        Function original{};
        bool created{};
    };

    std::array<Detour<DrawIndexed>, 2> drawIndexedDetours{};
    std::size_t drawIndexedDetourCount{};
    std::array<Detour<Draw>, 2> drawDetours{};
    std::size_t drawDetourCount{};
    std::array<std::atomic_uint64_t, 2> drawIndexedCalls{};
    std::array<std::atomic_uint64_t, 2> drawCalls{};
    std::array<Detour<DrawIndexedInstanced>, 2>
        drawIndexedInstancedDetours{};
    std::size_t drawIndexedInstancedDetourCount{};
    std::array<Detour<DrawInstanced>, 2> drawInstancedDetours{};
    std::size_t drawInstancedDetourCount{};
    std::array<std::atomic_uint64_t, 2> drawIndexedInstancedCalls{};
    std::array<std::atomic_uint64_t, 2> drawInstancedCalls{};

    [[nodiscard]] void* targetFor(
        ID3D11DeviceContext* context,
        std::size_t index) noexcept
    {
        if (!context) {
            return nullptr;
        }
        return (*reinterpret_cast<void***>(context))[index];
    }

    template <class Function, std::size_t Capacity>
    [[nodiscard]] Function originalFor(
        ID3D11DeviceContext* context,
        const std::array<Detour<Function>, Capacity>& detours,
        std::size_t count,
        std::size_t vtableIndex) noexcept
    {
        auto* target = targetFor(context, vtableIndex);
        for (std::size_t index = 0; index < count; ++index) {
            if (detours[index].target == target) {
                return detours[index].original;
            }
        }
        return nullptr;
    }

    void STDMETHODCALLTYPE hookDrawIndexed(
        ID3D11DeviceContext* context,
        UINT indexCount,
        UINT startIndexLocation,
        INT baseVertexLocation) noexcept
    {
        if (const auto original = originalFor(
                context,
                drawIndexedDetours,
                drawIndexedDetourCount,
                drawIndexedVtableIndex)) {
            original(
                context,
                indexCount,
                startIndexLocation,
                baseVertexLocation);
            const auto type = context->GetType();
            if (type <= D3D11_DEVICE_CONTEXT_DEFERRED) {
                drawIndexedCalls[type].fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
        }
    }

    void STDMETHODCALLTYPE hookDraw(
        ID3D11DeviceContext* context,
        UINT vertexCount,
        UINT startVertexLocation) noexcept
    {
        if (const auto original = originalFor(
                context,
                drawDetours,
                drawDetourCount,
                drawVtableIndex)) {
            original(context, vertexCount, startVertexLocation);
            const auto type = context->GetType();
            if (type <= D3D11_DEVICE_CONTEXT_DEFERRED) {
                drawCalls[type].fetch_add(1, std::memory_order_relaxed);
            }
        }
    }

    void STDMETHODCALLTYPE hookDrawIndexedInstanced(
        ID3D11DeviceContext* context,
        UINT indexCountPerInstance,
        UINT instanceCount,
        UINT startIndexLocation,
        INT baseVertexLocation,
        UINT startInstanceLocation) noexcept
    {
        if (const auto original = originalFor(
                context,
                drawIndexedInstancedDetours,
                drawIndexedInstancedDetourCount,
                drawIndexedInstancedVtableIndex)) {
            original(
                context,
                indexCountPerInstance,
                instanceCount,
                startIndexLocation,
                baseVertexLocation,
                startInstanceLocation);
            const auto type = context->GetType();
            if (type <= D3D11_DEVICE_CONTEXT_DEFERRED) {
                drawIndexedInstancedCalls[type].fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
        }
    }

    void STDMETHODCALLTYPE hookDrawInstanced(
        ID3D11DeviceContext* context,
        UINT vertexCountPerInstance,
        UINT instanceCount,
        UINT startVertexLocation,
        UINT startInstanceLocation) noexcept
    {
        if (const auto original = originalFor(
                context,
                drawInstancedDetours,
                drawInstancedDetourCount,
                drawInstancedVtableIndex)) {
            original(
                context,
                vertexCountPerInstance,
                instanceCount,
                startVertexLocation,
                startInstanceLocation);
            const auto type = context->GetType();
            if (type <= D3D11_DEVICE_CONTEXT_DEFERRED) {
                drawInstancedCalls[type].fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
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

    template <class Function, std::size_t Capacity>
    [[nodiscard]] bool discover(
        ID3D11DeviceContext* context,
        std::size_t vtableIndex,
        std::array<Detour<Function>, Capacity>& detours,
        std::size_t& count) noexcept
    {
        auto* target = targetFor(context, vtableIndex);
        if (!belongsToD3D11(target)) {
            return false;
        }
        for (std::size_t index = 0; index < count; ++index) {
            if (detours[index].target == target) {
                return true;
            }
        }
        if (count >= detours.size()) {
            return false;
        }
        detours[count++].target = target;
        return true;
    }

    template <class Function, std::size_t Capacity>
    [[nodiscard]] bool createHooks(
        std::array<Detour<Function>, Capacity>& detours,
        std::size_t count,
        void* hook) noexcept
    {
        for (std::size_t index = 0; index < count; ++index) {
            void* trampoline{};
            if (MH_CreateHook(detours[index].target, hook, &trampoline) !=
                    MH_OK ||
                !trampoline) {
                return false;
            }
            detours[index].original = reinterpret_cast<Function>(trampoline);
            detours[index].created = true;
        }
        return true;
    }

    template <class Function, std::size_t Capacity>
    void removeHooks(
        std::array<Detour<Function>, Capacity>& detours,
        std::size_t count,
        bool& succeeded) noexcept
    {
        for (std::size_t remaining = count; remaining > 0; --remaining) {
            auto& detour = detours[remaining - 1];
            if (!detour.created) {
                continue;
            }
            succeeded = MH_DisableHook(detour.target) == MH_OK && succeeded;
            succeeded = MH_RemoveHook(detour.target) == MH_OK && succeeded;
        }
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
    if (FAILED(D3D11CreateDevice(
            nullptr,
            D3D_DRIVER_TYPE_WARP,
            nullptr,
            0,
            nullptr,
            0,
            D3D11_SDK_VERSION,
            device.GetAddressOf(),
            &featureLevel,
            immediateContext.GetAddressOf())) ||
        !device || !immediateContext) {
        return fail("D3D11 WARP device creation failed");
    }

    ComPtr<ID3D11DeviceContext> deferredContext;
    if (FAILED(device->CreateDeferredContext(
            0,
            deferredContext.GetAddressOf())) ||
        !deferredContext) {
        return fail("D3D11 deferred-context creation failed");
    }

    for (auto* context : std::array<ID3D11DeviceContext*, 2>{
             immediateContext.Get(), deferredContext.Get() }) {
        if (!discover(
                context,
                drawIndexedVtableIndex,
                drawIndexedDetours,
                drawIndexedDetourCount) ||
            !discover(
                context,
                drawVtableIndex,
                drawDetours,
                drawDetourCount) ||
            !discover(
                context,
                drawIndexedInstancedVtableIndex,
                drawIndexedInstancedDetours,
                drawIndexedInstancedDetourCount) ||
            !discover(
                context,
                drawInstancedVtableIndex,
                drawInstancedDetours,
                drawInstancedDetourCount)) {
            return fail("live draw-method discovery failed");
        }
    }

    if (MH_Initialize() != MH_OK ||
        !createHooks(
            drawIndexedDetours,
            drawIndexedDetourCount,
            reinterpret_cast<void*>(&hookDrawIndexed)) ||
        !createHooks(
            drawDetours,
            drawDetourCount,
            reinterpret_cast<void*>(&hookDraw)) ||
        !createHooks(
            drawIndexedInstancedDetours,
            drawIndexedInstancedDetourCount,
            reinterpret_cast<void*>(&hookDrawIndexedInstanced)) ||
        !createHooks(
            drawInstancedDetours,
            drawInstancedDetourCount,
            reinterpret_cast<void*>(&hookDrawInstanced))) {
        (void)MH_Uninitialize();
        return fail("draw detour creation failed");
    }

    auto status = MH_OK;
    for (std::size_t index = 0;
         index < drawIndexedDetourCount && status == MH_OK;
         ++index) {
        status = MH_QueueEnableHook(drawIndexedDetours[index].target);
    }
    for (std::size_t index = 0;
         index < drawDetourCount && status == MH_OK;
         ++index) {
        status = MH_QueueEnableHook(drawDetours[index].target);
    }
    for (std::size_t index = 0;
         index < drawIndexedInstancedDetourCount && status == MH_OK;
         ++index) {
        status = MH_QueueEnableHook(
            drawIndexedInstancedDetours[index].target);
    }
    for (std::size_t index = 0;
         index < drawInstancedDetourCount && status == MH_OK;
         ++index) {
        status = MH_QueueEnableHook(drawInstancedDetours[index].target);
    }
    if (status == MH_OK) {
        status = MH_ApplyQueued();
    }
    if (status != MH_OK) {
        return fail("draw detour activation failed");
    }

    immediateContext->DrawIndexed(3, 0, 0);
    immediateContext->Draw(3, 0);
    immediateContext->DrawIndexedInstanced(3, 2, 0, 0, 0);
    immediateContext->DrawInstanced(3, 2, 0, 0);
    deferredContext->DrawIndexed(3, 0, 0);
    deferredContext->Draw(3, 0);
    deferredContext->DrawIndexedInstanced(3, 2, 0, 0, 0);
    deferredContext->DrawInstanced(3, 2, 0, 0);
    ComPtr<ID3D11CommandList> commandList;
    const auto finishResult = deferredContext->FinishCommandList(
        FALSE,
        commandList.GetAddressOf());
    if (SUCCEEDED(finishResult) && commandList) {
        immediateContext->ExecuteCommandList(commandList.Get(), FALSE);
    }

    const auto intercepted =
        drawIndexedCalls[D3D11_DEVICE_CONTEXT_IMMEDIATE].load(
            std::memory_order_relaxed) >= 1 &&
        drawIndexedCalls[D3D11_DEVICE_CONTEXT_DEFERRED].load(
            std::memory_order_relaxed) == 1 &&
        drawCalls[D3D11_DEVICE_CONTEXT_IMMEDIATE].load(
            std::memory_order_relaxed) >= 1 &&
        drawCalls[D3D11_DEVICE_CONTEXT_DEFERRED].load(
            std::memory_order_relaxed) == 1 &&
        drawIndexedInstancedCalls[D3D11_DEVICE_CONTEXT_IMMEDIATE].load(
            std::memory_order_relaxed) >= 1 &&
        drawIndexedInstancedCalls[D3D11_DEVICE_CONTEXT_DEFERRED].load(
            std::memory_order_relaxed) == 1 &&
        drawInstancedCalls[D3D11_DEVICE_CONTEXT_IMMEDIATE].load(
            std::memory_order_relaxed) >= 1 &&
        drawInstancedCalls[D3D11_DEVICE_CONTEXT_DEFERRED].load(
            std::memory_order_relaxed) == 1 &&
        SUCCEEDED(finishResult) && commandList;

    bool cleanupSucceeded = true;
    removeHooks(
        drawInstancedDetours,
        drawInstancedDetourCount,
        cleanupSucceeded);
    removeHooks(
        drawIndexedInstancedDetours,
        drawIndexedInstancedDetourCount,
        cleanupSucceeded);
    removeHooks(drawDetours, drawDetourCount, cleanupSucceeded);
    removeHooks(
        drawIndexedDetours,
        drawIndexedDetourCount,
        cleanupSucceeded);
    cleanupSucceeded = MH_Uninitialize() == MH_OK && cleanupSucceeded;
    if (!intercepted) {
        return fail("draw detours did not forward both methods and contexts");
    }
    if (!cleanupSucceeded) {
        return fail("draw detour cleanup failed");
    }
    return EXIT_SUCCESS;
}
