#include <MinHook.h>
#include <Windows.h>
#include <d3d11.h>
#include <d3dcompiler.h>
#include <wrl/client.h>

#include <array>
#include <atomic>
#include <cstddef>
#include <cstdlib>
#include <iostream>

namespace
{
    constexpr std::size_t createPixelShaderVtableIndex = 15;
    constexpr std::size_t pixelShaderSetShaderVtableIndex = 9;

    using CreatePixelShader = HRESULT(STDMETHODCALLTYPE*)(
        ID3D11Device*,
        const void*,
        SIZE_T,
        ID3D11ClassLinkage*,
        ID3D11PixelShader**);
    using PixelShaderSetShader = void(STDMETHODCALLTYPE*)(
        ID3D11DeviceContext*,
        ID3D11PixelShader*,
        ID3D11ClassInstance* const*,
        UINT);
    using Microsoft::WRL::ComPtr;

    struct BindDetour
    {
        void* target{};
        PixelShaderSetShader original{};
        bool created{};
    };

    CreatePixelShader originalCreatePixelShader{};
    void* createPixelShaderTarget{};
    std::array<BindDetour, 2> bindDetours{};
    std::size_t bindDetourCount{};
    std::atomic_uint64_t createCalls{};
    std::array<std::atomic_uint64_t, 2> bindCalls{};
    ID3D11PixelShader* createdShader{};

    [[nodiscard]] void* bindTargetFor(
        ID3D11DeviceContext* context) noexcept
    {
        if (!context) {
            return nullptr;
        }
        auto** vtable = *reinterpret_cast<void***>(context);
        return vtable[pixelShaderSetShaderVtableIndex];
    }

    [[nodiscard]] PixelShaderSetShader originalBindFor(
        ID3D11DeviceContext* context) noexcept
    {
        const auto* target = bindTargetFor(context);
        for (std::size_t index = 0; index < bindDetourCount; ++index) {
            if (bindDetours[index].target == target) {
                return bindDetours[index].original;
            }
        }
        return nullptr;
    }

    HRESULT STDMETHODCALLTYPE hookCreatePixelShader(
        ID3D11Device* device,
        const void* bytecode,
        SIZE_T bytecodeLength,
        ID3D11ClassLinkage* classLinkage,
        ID3D11PixelShader** shader) noexcept
    {
        if (!originalCreatePixelShader) {
            return E_UNEXPECTED;
        }
        const auto result = originalCreatePixelShader(
            device,
            bytecode,
            bytecodeLength,
            classLinkage,
            shader);
        if (SUCCEEDED(result) && shader && *shader) {
            createdShader = *shader;
            createCalls.fetch_add(1, std::memory_order_relaxed);
        }
        return result;
    }

    void STDMETHODCALLTYPE hookPixelShaderSetShader(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader,
        ID3D11ClassInstance* const* classInstances,
        UINT classInstanceCount) noexcept
    {
        if (const auto original = originalBindFor(context)) {
            original(context, shader, classInstances, classInstanceCount);
        }
        const auto type = context->GetType();
        if (shader == createdShader &&
            (type == D3D11_DEVICE_CONTEXT_IMMEDIATE ||
                type == D3D11_DEVICE_CONTEXT_DEFERRED)) {
            bindCalls[static_cast<std::size_t>(type)].fetch_add(
                1,
                std::memory_order_relaxed);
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

    auto** deviceVtable = *reinterpret_cast<void***>(device.Get());
    createPixelShaderTarget = deviceVtable[createPixelShaderVtableIndex];
    if (!belongsToD3D11(createPixelShaderTarget)) {
        return fail("live CreatePixelShader method is not owned by d3d11.dll");
    }

    const std::array<ID3D11DeviceContext*, 2> contexts{
        immediateContext.Get(),
        deferredContext.Get()
    };
    for (auto* context : contexts) {
        auto* target = bindTargetFor(context);
        if (!belongsToD3D11(target)) {
            return fail("live PSSetShader method is not owned by d3d11.dll");
        }
        bool duplicate{};
        for (std::size_t index = 0; index < bindDetourCount; ++index) {
            duplicate = duplicate || bindDetours[index].target == target;
        }
        if (!duplicate) {
            if (bindDetourCount >= bindDetours.size()) {
                return fail("too many D3D11 PSSetShader implementations");
            }
            bindDetours[bindDetourCount++].target = target;
        }
    }

    auto status = MH_Initialize();
    void* createTrampoline{};
    if (status != MH_OK ||
        MH_CreateHook(
            createPixelShaderTarget,
            reinterpret_cast<void*>(&hookCreatePixelShader),
            &createTrampoline) != MH_OK ||
        !createTrampoline) {
        (void)MH_Uninitialize();
        return fail("CreatePixelShader detour creation failed");
    }
    originalCreatePixelShader =
        reinterpret_cast<CreatePixelShader>(createTrampoline);
    for (std::size_t index = 0; index < bindDetourCount; ++index) {
        void* trampoline{};
        if (MH_CreateHook(
                bindDetours[index].target,
                reinterpret_cast<void*>(&hookPixelShaderSetShader),
                &trampoline) != MH_OK ||
            !trampoline) {
            (void)MH_Uninitialize();
            return fail("PSSetShader detour creation failed");
        }
        bindDetours[index].original =
            reinterpret_cast<PixelShaderSetShader>(trampoline);
        bindDetours[index].created = true;
    }
    status = MH_QueueEnableHook(createPixelShaderTarget);
    for (std::size_t index = 0;
         index < bindDetourCount && status == MH_OK;
         ++index) {
        status = MH_QueueEnableHook(bindDetours[index].target);
    }
    if (status == MH_OK) {
        status = MH_ApplyQueued();
    }
    if (status != MH_OK) {
        (void)MH_Uninitialize();
        return fail("pixel-shader detour activation failed");
    }

    constexpr char shaderSource[] =
        "float4 main() : SV_Target { return float4(1, 0, 0, 1); }";
    ComPtr<ID3DBlob> bytecode;
    ComPtr<ID3DBlob> errors;
    if (FAILED(D3DCompile(
            shaderSource,
            sizeof(shaderSource) - 1,
            nullptr,
            nullptr,
            nullptr,
            "main",
            "ps_5_0",
            0,
            0,
            bytecode.GetAddressOf(),
            errors.GetAddressOf())) ||
        !bytecode) {
        return fail("test pixel shader compilation failed");
    }

    ComPtr<ID3D11PixelShader> shader;
    if (FAILED(device->CreatePixelShader(
            bytecode->GetBufferPointer(),
            bytecode->GetBufferSize(),
            nullptr,
            shader.GetAddressOf())) ||
        !shader || createdShader != shader.Get()) {
        return fail("CreatePixelShader detour did not observe the object");
    }

    immediateContext->PSSetShader(shader.Get(), nullptr, 0);
    deferredContext->PSSetShader(shader.Get(), nullptr, 0);
    ComPtr<ID3D11PixelShader> boundShader;
    immediateContext->PSGetShader(
        boundShader.GetAddressOf(),
        nullptr,
        nullptr);
    const auto intercepted = createCalls.load(std::memory_order_relaxed) == 1 &&
        bindCalls[D3D11_DEVICE_CONTEXT_IMMEDIATE].load(
            std::memory_order_relaxed) == 1 &&
        bindCalls[D3D11_DEVICE_CONTEXT_DEFERRED].load(
            std::memory_order_relaxed) == 1;
    const auto forwarded = boundShader.Get() == shader.Get();

    bool cleanupSucceeded = true;
    for (std::size_t remaining = bindDetourCount; remaining > 0; --remaining) {
        const auto index = remaining - 1;
        cleanupSucceeded =
            MH_DisableHook(bindDetours[index].target) == MH_OK &&
            MH_RemoveHook(bindDetours[index].target) == MH_OK &&
            cleanupSucceeded;
    }
    cleanupSucceeded =
        MH_DisableHook(createPixelShaderTarget) == MH_OK &&
        MH_RemoveHook(createPixelShaderTarget) == MH_OK &&
        MH_Uninitialize() == MH_OK &&
        cleanupSucceeded;
    if (!intercepted) {
        return fail("detours did not observe creation/binds on both contexts");
    }
    if (!forwarded) {
        return fail("PSSetShader detour did not preserve immediate state");
    }
    if (!cleanupSucceeded) {
        return fail("detour cleanup failed");
    }
    return EXIT_SUCCESS;
}
