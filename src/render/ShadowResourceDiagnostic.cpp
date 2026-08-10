#include "PCH.h"

#include "render/ShadowResourceDiagnostic.h"

#include "render/D3D11Bootstrap.h"
#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <MinHook.h>

#include <array>
#include <cmath>
#include <cstring>
#include <limits>

#include <d3d11.h>
#include <wrl/client.h>

namespace godrays::render
{
    namespace
    {
        constexpr std::uintptr_t directionalShadowRenderRva = 0x290D640;
        constexpr std::array<std::uintptr_t, directionalShadowCallsiteCount>
            renderCallsiteRvas{
                0x2844099,
                0x2844154,
                0x2847921
            };
        constexpr std::size_t callsitePrefixSize = 16;
        constexpr std::uint64_t maximumCaptureAttempts = 4096;
        constexpr std::size_t outputMergerSetRenderTargetsVtableIndex = 33;

        constexpr std::uintptr_t cascadeCountOffset = 0x190;
        constexpr std::uintptr_t cascadeEntriesOffset = 0x198;
        constexpr std::uintptr_t cascadeEntryStride = 0x110;
        constexpr std::uintptr_t cascadeCameraOffset = 0x40;
        constexpr std::uintptr_t cascadeTexelScaleOffset = 0xE0;
        constexpr std::uintptr_t cascadeRawFieldE8Offset = 0xE8;
        constexpr std::uintptr_t cascadeRawFieldECOffset = 0xEC;
        constexpr std::uintptr_t cascadeRawFieldF0Offset = 0xF0;
        constexpr std::uintptr_t cascadeRawFieldF4Offset = 0xF4;

        constexpr std::array<std::uint8_t, 18>
            directionalShadowRenderPrologue{
                0x48, 0x89, 0x5C, 0x24, 0x10,
                0x48, 0x89, 0x74, 0x24, 0x18,
                0x55, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57
            };
        constexpr std::array<
            std::array<std::uint8_t, 5>,
            directionalShadowCallsiteCount>
            originalRenderCalls{{
                { 0xE8, 0xA2, 0x95, 0x0C, 0x00 },
                { 0xE8, 0xE7, 0x94, 0x0C, 0x00 },
                { 0xE8, 0x1A, 0x5D, 0x0C, 0x00 }
            }};
        constexpr std::array<
            std::array<std::uint8_t, 21>,
            directionalShadowCallsiteCount>
            renderCallsiteBoundaries{{
                {
                    0x8D, 0x15, 0xC1, 0x1D, 0x04, 0x04,
                    0x41, 0x80, 0xC1, 0x02,
                    0x44, 0x8B, 0xC7, 0x48, 0x8B, 0xCB,
                    0xE8, 0xA2, 0x95, 0x0C, 0x00
                },
                {
                    0x00, 0x00, 0x41, 0x0F, 0x94, 0xC1,
                    0x44, 0x8B, 0xC7, 0x48, 0x8B, 0xCB,
                    0x41, 0x80, 0xC1, 0x02,
                    0xE8, 0xE7, 0x94, 0x0C, 0x00
                },
                {
                    0x15, 0x3A, 0xE5, 0x03, 0x04,
                    0x41, 0x0F, 0x94, 0xC1,
                    0x48, 0x8B, 0xCF,
                    0x41, 0x80, 0xC1, 0x02,
                    0xE8, 0x1A, 0x5D, 0x0C, 0x00
                }
            }};

        using RenderDirectionalShadows = void (*)(
            std::uintptr_t,
            std::uintptr_t,
            std::uint32_t,
            std::uintptr_t);
        using OutputMergerSetRenderTargets = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            UINT,
            ID3D11RenderTargetView* const*,
            ID3D11DepthStencilView*);
        using Microsoft::WRL::ComPtr;

        struct DetourPatchIdentity
        {
            const void* patchAddress{};
            const void* destination{};
        };

        struct GroupObservation
        {
            bool readable{};
            std::uintptr_t group{};
            std::uintptr_t entries{};
            std::uint32_t cascadeMask{};
            std::uint32_t cascadeCount{};
            std::array<
                DirectionalShadowCascadeSnapshot,
                maximumDirectionalShadowCascades>
                cascades{};
        };

        struct RetainedResource
        {
            ComPtr<IUnknown> identity;
            ComPtr<ID3D11ShaderResourceView> shaderResourceView;
            DirectionalShadowResourceSnapshot observation{};
        };

        struct ActiveDirectionalShadowScope
        {
            std::uint32_t sourceIndex{};
            const GroupObservation* group{};
        };

        std::mutex lifecycleMutex;
        std::mutex captureMutex;
        std::atomic<bool> installed{};
        std::atomic<bool> captureRequested{};
        std::atomic<bool> qualified{};
        std::atomic<bool> timedOut{};
        std::atomic<std::uint64_t> hookInvocations{};
        std::atomic<std::uint64_t> captureAttempts{};
        std::atomic<std::uint64_t> successfulCaptures{};
        std::atomic<bool> outputMergerInstallAttempted{};
        std::atomic<bool> outputMergerDetourInstalled{};
        std::atomic<bool> outputMergerStrictPassThrough{};
        std::uintptr_t directionalShadowRenderTarget{};
        std::array<std::uintptr_t, directionalShadowCallsiteCount>
            renderCallsites{};
        RenderDirectionalShadows originalDirectionalShadowRender{};
        std::array<
            runtime::ExecutableCallPatch,
            directionalShadowCallsiteCount>
            callPatches{};
        std::array<RetainedResource, maximumDirectionalShadowResources>
            retainedResources{};
        std::size_t retainedResourceCount{};
        GroupObservation lastGroupObservation{};
        std::uint32_t lastSourceIndex{};
        void* outputMergerTarget{};
        OutputMergerSetRenderTargets originalOutputMergerSetRenderTargets{};
        DetourPatchIdentity outputMergerPatch{};
        bool minHookInitialized{};
        bool outputMergerCreated{};
        bool outputMergerActivated{};
        thread_local const ActiveDirectionalShadowScope*
            activeDirectionalShadowScope{};

        template <class Value>
        [[nodiscard]] bool readProcessValue(
            std::uintptr_t address,
            Value& value) noexcept
        {
            SIZE_T bytesRead{};
            return address != 0 &&
                ReadProcessMemory(
                    GetCurrentProcess(),
                    reinterpret_cast<const void*>(address),
                    &value,
                    sizeof(value),
                    &bytesRead) != FALSE &&
                bytesRead == sizeof(value);
        }

        [[nodiscard]] bool plausiblePointer(std::uintptr_t value) noexcept
        {
            return value >= 0x10000 &&
                value <= 0x00007FFFFFFFFFFFULL;
        }

        [[nodiscard]] ComPtr<IUnknown> identity(IUnknown* value) noexcept
        {
            ComPtr<IUnknown> result;
            if (value) {
                (void)value->QueryInterface(
                    IID_PPV_ARGS(result.GetAddressOf()));
            }
            return result;
        }

        [[nodiscard]] bool observeGroup(
            std::uintptr_t group,
            std::uint32_t cascadeMask,
            GroupObservation& output) noexcept
        {
            output = {};
            output.group = group;
            output.cascadeMask = cascadeMask;
            if (!plausiblePointer(group)) {
                return false;
            }

            if (!readProcessValue(
                    group + cascadeCountOffset,
                    output.cascadeCount) ||
                !readProcessValue(
                    group + cascadeEntriesOffset,
                    output.entries) ||
                output.cascadeCount == 0 ||
                output.cascadeCount > maximumDirectionalShadowCascades ||
                !plausiblePointer(output.entries)) {
                return false;
            }

            constexpr auto maximumEntryAdvance =
                cascadeEntryStride * (maximumDirectionalShadowCascades - 1);
            if (output.entries >
                (std::numeric_limits<std::uintptr_t>::max)() -
                    maximumEntryAdvance) {
                return false;
            }

            for (std::uint32_t index = 0;
                 index < output.cascadeCount;
                 ++index) {
                const auto entry = output.entries +
                    static_cast<std::uintptr_t>(index) *
                        cascadeEntryStride;
                auto& cascade = output.cascades[index];
                cascade.readable =
                    readProcessValue(
                        entry + cascadeCameraOffset,
                        cascade.camera) &&
                    readProcessValue(
                        entry + cascadeTexelScaleOffset,
                        cascade.texelScale) &&
                    readProcessValue(
                        entry + cascadeRawFieldE8Offset,
                        cascade.rawFieldE8) &&
                    readProcessValue(
                        entry + cascadeRawFieldECOffset,
                        cascade.rawFieldEC) &&
                    readProcessValue(
                        entry + cascadeRawFieldF0Offset,
                        cascade.rawFieldF0) &&
                    readProcessValue(
                        entry + cascadeRawFieldF4Offset,
                        cascade.rawFieldF4) &&
                    plausiblePointer(cascade.camera) &&
                    std::isfinite(cascade.texelScale);
            }

            output.readable = true;
            return true;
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
                if (view.Texture2DArray.ArraySize == 0) {
                    return false;
                }
                mip = view.Texture2DArray.MipSlice;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMS:
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY:
                if (view.Texture2DMSArray.ArraySize == 0) {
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
                if (viewDescription.Texture2DArray.ArraySize == 0) {
                    return E_INVALIDARG;
                }
                description.ViewDimension =
                    D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
                description.Texture2DArray.MostDetailedMip =
                    viewDescription.Texture2DArray.MipSlice;
                description.Texture2DArray.MipLevels = 1;
                description.Texture2DArray.FirstArraySlice =
                    viewDescription.Texture2DArray.FirstArraySlice;
                description.Texture2DArray.ArraySize =
                    viewDescription.Texture2DArray.ArraySize;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY:
                if (viewDescription.Texture2DMSArray.ArraySize == 0) {
                    return E_INVALIDARG;
                }
                description.ViewDimension =
                    D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY;
                description.Texture2DMSArray.FirstArraySlice =
                    viewDescription.Texture2DMSArray.FirstArraySlice;
                description.Texture2DMSArray.ArraySize =
                    viewDescription.Texture2DMSArray.ArraySize;
                break;
            default:
                return E_INVALIDARG;
            }
            return device->CreateShaderResourceView(
                texture,
                &description,
                output.GetAddressOf());
        }

        [[nodiscard]] bool isExecutableAddress(const void* address) noexcept
        {
            MEMORY_BASIC_INFORMATION information{};
            if (!address || VirtualQuery(
                    address,
                    &information,
                    sizeof(information)) != sizeof(information) ||
                information.State != MEM_COMMIT ||
                (information.Protect &
                    (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            const auto protection = information.Protect & 0xFFu;
            return protection == PAGE_EXECUTE ||
                protection == PAGE_EXECUTE_READ ||
                protection == PAGE_EXECUTE_READWRITE ||
                protection == PAGE_EXECUTE_WRITECOPY;
        }

        [[nodiscard]] bool addressBelongsToModule(
            const void* address,
            HMODULE expectedModule) noexcept
        {
            HMODULE owner{};
            return address && expectedModule &&
                GetModuleHandleExA(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCSTR>(address),
                    &owner) != FALSE &&
                owner == expectedModule;
        }

        [[nodiscard]] bool captureMinHookPatchIdentity(
            const void* target,
            DetourPatchIdentity& identity) noexcept
        {
            identity = {};
            const auto entryAddress =
                reinterpret_cast<std::uintptr_t>(target);
            std::array<std::uint8_t, 2> entry{};
            if (!runtime::readProcessBytes(entryAddress, entry)) {
                return false;
            }

            auto patchAddress = entryAddress;
            if (entry[0] == 0xEB) {
                std::int8_t shortDisplacement{};
                std::memcpy(
                    &shortDisplacement,
                    entry.data() + 1,
                    sizeof(shortDisplacement));
                if (shortDisplacement != -7 || entryAddress < 5) {
                    return false;
                }
                patchAddress -= 5;
            }

            std::array<std::uint8_t, 5> patch{};
            if (!runtime::readProcessBytes(patchAddress, patch) ||
                patch[0] != 0xE9) {
                return false;
            }
            std::int32_t displacement{};
            std::memcpy(
                &displacement,
                patch.data() + 1,
                sizeof(displacement));
            const auto destinationAddress = runtime::relativeCallTarget(
                patchAddress,
                displacement);
            const auto* destination =
                reinterpret_cast<const void*>(destinationAddress);
            if (!isExecutableAddress(destination)) {
                return false;
            }
            identity = {
                .patchAddress = reinterpret_cast<const void*>(patchAddress),
                .destination = destination
            };
            return true;
        }

        [[nodiscard]] bool outputMergerDetourPatchOwned() noexcept
        {
            DetourPatchIdentity current{};
            return outputMergerPatch.patchAddress &&
                outputMergerPatch.destination && outputMergerTarget &&
                captureMinHookPatchIdentity(outputMergerTarget, current) &&
                current.patchAddress == outputMergerPatch.patchAddress &&
                current.destination == outputMergerPatch.destination;
        }

        [[nodiscard]] const char* minHookStatusName(
            MH_STATUS status) noexcept
        {
            const auto* name = MH_StatusToString(status);
            return name ? name : "MH_UNKNOWN_STATUS";
        }

        [[nodiscard]] bool rollbackOutputMergerDetour() noexcept
        {
            outputMergerStrictPassThrough.store(
                true,
                std::memory_order_release);
            if (outputMergerCreated && outputMergerTarget) {
                const auto disableStatus =
                    MH_DisableHook(outputMergerTarget);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    outputMergerDetourInstalled.store(
                        outputMergerActivated,
                        std::memory_order_release);
                    return false;
                }
                const auto removeStatus =
                    MH_RemoveHook(outputMergerTarget);
                if (removeStatus != MH_OK) {
                    return false;
                }
            }
            const auto uninitializeStatus = !minHookInitialized ||
                MH_Uninitialize() == MH_OK;
            minHookInitialized = false;
            outputMergerCreated = false;
            outputMergerActivated = false;
            outputMergerTarget = nullptr;
            originalOutputMergerSetRenderTargets = nullptr;
            outputMergerPatch = {};
            outputMergerDetourInstalled.store(
                false,
                std::memory_order_release);
            return uninitializeStatus;
        }

        void STDMETHODCALLTYPE hookOutputMergerSetRenderTargets(
            ID3D11DeviceContext* context,
            UINT renderTargetCount,
            ID3D11RenderTargetView* const* renderTargetViews,
            ID3D11DepthStencilView* depthStencilView) noexcept;

        [[nodiscard]] bool installOutputMergerDetourIfReady() noexcept
        {
            std::scoped_lock lock(lifecycleMutex);
            if (outputMergerDetourInstalled.load(
                    std::memory_order_acquire)) {
                return outputMergerDetourPatchOwned();
            }
            if (outputMergerInstallAttempted.load(
                    std::memory_order_acquire) ||
                !captureRequested.load(std::memory_order_acquire)) {
                return false;
            }

            auto* context = capturedD3D11Context();
            if (!context) {
                return false;
            }
            outputMergerInstallAttempted.store(
                true,
                std::memory_order_release);

            void** contextVtable{};
            if (!readProcessValue(
                    reinterpret_cast<std::uintptr_t>(context),
                    contextVtable) ||
                !contextVtable ||
                !readProcessValue(
                    reinterpret_cast<std::uintptr_t>(contextVtable) +
                        outputMergerSetRenderTargetsVtableIndex *
                            sizeof(void*),
                    outputMergerTarget)) {
                logging::critical(
                    "D3D11 output-merger vtable identity could not be read; scoped shadow capture remains disabled.");
                return false;
            }

            const auto d3d11 = GetModuleHandleW(L"d3d11.dll");
            if (!isExecutableAddress(outputMergerTarget) ||
                !addressBelongsToModule(outputMergerTarget, d3d11)) {
                logging::critical(
                    "D3D11 output-merger method identity gate rejected target={}; scoped shadow capture remains disabled.",
                    outputMergerTarget);
                outputMergerTarget = nullptr;
                return false;
            }

            auto status = MH_Initialize();
            if (status != MH_OK) {
                logging::critical(
                    "MinHook initialization for scoped output-merger capture failed: {} ({}).",
                    minHookStatusName(status),
                    static_cast<int>(status));
                return false;
            }
            minHookInitialized = true;

            void* trampoline{};
            status = MH_CreateHook(
                outputMergerTarget,
                reinterpret_cast<void*>(
                    &hookOutputMergerSetRenderTargets),
                &trampoline);
            if (status != MH_OK || !isExecutableAddress(trampoline)) {
                logging::critical(
                    "D3D11 output-merger detour creation/prologue validation failed: {} ({}), trampoline={}.",
                    minHookStatusName(status),
                    static_cast<int>(status),
                    trampoline);
                const auto restored = rollbackOutputMergerDetour();
                if (!restored) {
                    logging::critical(
                        "Output-merger detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                }
                return false;
            }
            outputMergerCreated = true;
            originalOutputMergerSetRenderTargets =
                reinterpret_cast<OutputMergerSetRenderTargets>(trampoline);

            status = MH_QueueEnableHook(outputMergerTarget);
            if (status == MH_OK) {
                status = MH_ApplyQueued();
            }
            outputMergerActivated = status == MH_OK;
            outputMergerDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            if (!outputMergerActivated ||
                !captureMinHookPatchIdentity(
                    outputMergerTarget,
                    outputMergerPatch)) {
                logging::critical(
                    "D3D11 output-merger detour activation/ownership validation failed: {} ({}).",
                    minHookStatusName(status),
                    static_cast<int>(status));
                const auto restored = rollbackOutputMergerDetour();
                if (!restored) {
                    logging::critical(
                        "Output-merger detour activation failure could not be rolled back; resident hook is strict pass-through.");
                }
                return false;
            }

            outputMergerStrictPassThrough.store(
                false,
                std::memory_order_release);
            logging::info(
                "Installed validated D3D11 scoped output-merger detour: vtableIndex={}, target={}, patch={}, destination={}; complete native COM vtables remain untouched.",
                outputMergerSetRenderTargetsVtableIndex,
                outputMergerTarget,
                outputMergerPatch.patchAddress,
                outputMergerPatch.destination);
            return true;
        }

        void recordGroupObservation(
            std::uint32_t sourceIndex,
            const GroupObservation& group) noexcept
        {
            std::scoped_lock lock(captureMutex);
            lastSourceIndex = sourceIndex;
            lastGroupObservation = group;
        }

        void finishCaptureBudgetIfNeeded(std::uint64_t attempt) noexcept
        {
            if (attempt <= maximumCaptureAttempts) {
                return;
            }
            if (captureRequested.exchange(false, std::memory_order_acq_rel)) {
                timedOut.store(true, std::memory_order_release);
                outputMergerStrictPassThrough.store(
                    true,
                    std::memory_order_release);
                std::size_t uniqueResources{};
                {
                    std::scoped_lock lock(captureMutex);
                    uniqueResources = retainedResourceCount;
                }
                logging::info(
                    "Directional-shadow scoped output-merger census completed its bounded {}-bind window: depthBinds={}, unique={}, shaderReadableObserved={}.",
                    maximumCaptureAttempts,
                    successfulCaptures.load(std::memory_order_relaxed),
                    uniqueResources,
                    qualified.load(std::memory_order_acquire));
            }
        }

        void captureScopedDepthBinding(
            ID3D11DeviceContext* context,
            UINT renderTargetCount,
            ID3D11DepthStencilView* depthView) noexcept
        {
            const auto* scope = activeDirectionalShadowScope;
            if (!scope || !scope->group ||
                outputMergerStrictPassThrough.load(
                    std::memory_order_acquire) ||
                !captureRequested.load(std::memory_order_acquire) ||
                !context) {
                return;
            }

            const auto attempt = captureAttempts.fetch_add(
                1,
                std::memory_order_relaxed) + 1;
            if (attempt > maximumCaptureAttempts) {
                finishCaptureBudgetIfNeeded(attempt);
                return;
            }

            const auto& group = *scope->group;
            const auto sourceIndex = scope->sourceIndex;
            ComPtr<ID3D11Device> bindingDevice;
            context->GetDevice(bindingDevice.GetAddressOf());
            auto* device = capturedD3D11Device();
            if (!device || bindingDevice.Get() != device || !depthView) {
                return;
            }

            ComPtr<ID3D11Resource> depthResource;
            depthView->GetResource(depthResource.GetAddressOf());
            ComPtr<ID3D11Texture2D> depthTexture;
            if (!depthResource || FAILED(depthResource.As(&depthTexture)) ||
                !depthTexture) {
                return;
            }
            auto depthIdentity = identity(depthTexture.Get());
            if (!depthIdentity) {
                return;
            }

            successfulCaptures.fetch_add(1, std::memory_order_relaxed);
            const auto sourceBit = 1u << sourceIndex;
            {
                std::scoped_lock lock(captureMutex);
                for (std::size_t index = 0;
                     index < retainedResourceCount;
                     ++index) {
                    auto& retained = retainedResources[index];
                    if (retained.identity.Get() == depthIdentity.Get()) {
                        retained.observation.sourceMask |= sourceBit;
                        retained.observation.cascadeMask |=
                            group.cascadeMask;
                        retained.observation.renderTargetCount =
                            (std::max)(
                                retained.observation.renderTargetCount,
                                renderTargetCount);
                        ++retained.observation.observations;
                        return;
                    }
                }
                if (retainedResourceCount >= retainedResources.size()) {
                    captureRequested.store(false, std::memory_order_release);
                    outputMergerStrictPassThrough.store(
                        true,
                        std::memory_order_release);
                    logging::info(
                        "Directional-shadow resource census filled its fixed {}-resource capacity and is now disabled.",
                        retainedResources.size());
                    return;
                }
            }

            D3D11_TEXTURE2D_DESC textureDescription{};
            D3D11_DEPTH_STENCIL_VIEW_DESC viewDescription{};
            depthTexture->GetDesc(&textureDescription);
            depthView->GetDesc(&viewDescription);
            std::uint32_t width{};
            std::uint32_t height{};
            if (!depthExtent(
                    textureDescription,
                    viewDescription,
                    width,
                    height)) {
                return;
            }

            std::uint32_t firstArraySlice{};
            std::uint32_t viewArraySize{ 1 };
            if (viewDescription.ViewDimension ==
                D3D11_DSV_DIMENSION_TEXTURE2DARRAY) {
                firstArraySlice =
                    viewDescription.Texture2DArray.FirstArraySlice;
                viewArraySize = viewDescription.Texture2DArray.ArraySize;
            } else if (viewDescription.ViewDimension ==
                D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY) {
                firstArraySlice =
                    viewDescription.Texture2DMSArray.FirstArraySlice;
                viewArraySize = viewDescription.Texture2DMSArray.ArraySize;
            }

            const auto srvFormat = shaderResourceFormat(
                textureDescription.Format,
                viewDescription.Format);
            ComPtr<ID3D11ShaderResourceView> shaderResourceView;
            const auto srvResult = createDepthShaderResourceView(
                device,
                depthTexture.Get(),
                textureDescription,
                viewDescription,
                srvFormat,
                shaderResourceView);

            DirectionalShadowResourceSnapshot observation{
                .observed = true,
                .shaderResourceBound =
                    (textureDescription.BindFlags &
                        D3D11_BIND_SHADER_RESOURCE) != 0,
                .shaderResourceViewCreated =
                    SUCCEEDED(srvResult) && shaderResourceView,
                .sourceMask = sourceBit,
                .cascadeMask = group.cascadeMask,
                .renderTargetCount = renderTargetCount,
                .identity = reinterpret_cast<std::uintptr_t>(
                    depthIdentity.Get()),
                .observations = 1,
                .width = width,
                .height = height,
                .textureFormat = static_cast<std::uint32_t>(
                    textureDescription.Format),
                .bindFlags = textureDescription.BindFlags,
                .sampleCount = textureDescription.SampleDesc.Count,
                .textureArraySize = textureDescription.ArraySize,
                .viewFormat = static_cast<std::uint32_t>(
                    viewDescription.Format),
                .viewDimension = static_cast<std::uint32_t>(
                    viewDescription.ViewDimension),
                .firstArraySlice = firstArraySlice,
                .viewArraySize = viewArraySize,
                .shaderResourceFormat = static_cast<std::uint32_t>(
                    srvFormat),
                .shaderResourceResult = srvResult
            };

            bool inserted{};
            std::size_t resourceIndex{};
            {
                std::scoped_lock lock(captureMutex);
                for (std::size_t index = 0;
                     index < retainedResourceCount;
                     ++index) {
                    auto& retained = retainedResources[index];
                    if (retained.identity.Get() == depthIdentity.Get()) {
                        retained.observation.sourceMask |= sourceBit;
                        retained.observation.cascadeMask |=
                            group.cascadeMask;
                        retained.observation.renderTargetCount =
                            (std::max)(
                                retained.observation.renderTargetCount,
                                renderTargetCount);
                        ++retained.observation.observations;
                        return;
                    }
                }
                if (retainedResourceCount < retainedResources.size()) {
                    resourceIndex = retainedResourceCount++;
                    retainedResources[resourceIndex] = {
                        .identity = std::move(depthIdentity),
                        .shaderResourceView = std::move(shaderResourceView),
                        .observation = observation
                    };
                    inserted = true;
                }
            }
            if (!inserted) {
                return;
            }

            logging::info(
                "Directional-shadow scoped OM bind {} observed DSV resource #{}: id=0x{:X}, sources=0x{:X}, cascadeMask=0x{:X}, renderTargets={}, {}x{}, textureFormat={}, bind=0x{:X}, samples={}, textureArray={}, DSV format={}, dimension={}, slices=[{},{}], SRV format={}, created={}, result=0x{:08X}; group=0x{:X}, entries=0x{:X}, cascadeCount={}, groupReadable={}.",
                sourceIndex,
                resourceIndex,
                observation.identity,
                observation.sourceMask,
                observation.cascadeMask,
                observation.renderTargetCount,
                observation.width,
                observation.height,
                observation.textureFormat,
                observation.bindFlags,
                observation.sampleCount,
                observation.textureArraySize,
                observation.viewFormat,
                observation.viewDimension,
                observation.firstArraySlice,
                observation.viewArraySize,
                observation.shaderResourceFormat,
                observation.shaderResourceViewCreated,
                static_cast<std::uint32_t>(observation.shaderResourceResult),
                group.group,
                group.entries,
                group.cascadeCount,
                group.readable);
            if (group.readable) {
                for (std::uint32_t index = 0;
                     index < group.cascadeCount;
                     ++index) {
                    const auto& cascade = group.cascades[index];
                    logging::info(
                        "Directional-shadow cascade {}: readable={}, camera=0x{:X}, texelScale={}, rawFields[E8,EC,F0,F4]=[{},{},{},{}].",
                        index,
                        cascade.readable,
                        cascade.camera,
                        cascade.texelScale,
                        cascade.rawFieldE8,
                        cascade.rawFieldEC,
                        cascade.rawFieldF0,
                        cascade.rawFieldF4);
                }
            }
            if (observation.shaderResourceViewCreated &&
                !qualified.exchange(true, std::memory_order_acq_rel)) {
                logging::info(
                    "Captured a shader-readable DSV from inside the guarded directional-shadow output-merger scope; semantic shadow-atlas qualification now depends on the complete scoped resource census.");
            }
        }

        void STDMETHODCALLTYPE hookOutputMergerSetRenderTargets(
            ID3D11DeviceContext* context,
            UINT renderTargetCount,
            ID3D11RenderTargetView* const* renderTargetViews,
            ID3D11DepthStencilView* depthStencilView) noexcept
        {
            if (!outputMergerStrictPassThrough.load(
                    std::memory_order_acquire) &&
                captureRequested.load(std::memory_order_acquire) &&
                activeDirectionalShadowScope) {
                try {
                    captureScopedDepthBinding(
                        context,
                        renderTargetCount,
                        depthStencilView);
                } catch (const std::exception& error) {
                    logging::error(
                        "Scoped directional-shadow output-merger capture contained a C++ exception: {}",
                        error.what());
                } catch (...) {
                    logging::error(
                        "Scoped directional-shadow output-merger capture contained an unknown C++ exception.");
                }
            }
            if (originalOutputMergerSetRenderTargets) {
                originalOutputMergerSetRenderTargets(
                    context,
                    renderTargetCount,
                    renderTargetViews,
                    depthStencilView);
            }
        }

        class ScopedDirectionalShadowCapture final
        {
        public:
            ScopedDirectionalShadowCapture(
                std::uint32_t sourceIndex,
                const GroupObservation& group) noexcept :
                previous_(activeDirectionalShadowScope),
                current_{
                    .sourceIndex = sourceIndex,
                    .group = std::addressof(group)
                }
            {
                activeDirectionalShadowScope = std::addressof(current_);
            }

            ~ScopedDirectionalShadowCapture()
            {
                activeDirectionalShadowScope = previous_;
            }

            ScopedDirectionalShadowCapture(
                const ScopedDirectionalShadowCapture&) = delete;
            ScopedDirectionalShadowCapture& operator=(
                const ScopedDirectionalShadowCapture&) = delete;

        private:
            const ActiveDirectionalShadowScope* previous_{};
            ActiveDirectionalShadowScope current_{};
        };

        void invokeDirectionalShadowHook(
            std::uint32_t sourceIndex,
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            std::uintptr_t renderMode) noexcept
        {
            hookInvocations.fetch_add(1, std::memory_order_relaxed);
            GroupObservation groupObservation;
            if (captureRequested.load(std::memory_order_acquire)) {
                try {
                    (void)observeGroup(
                        group,
                        cascadeMask,
                        groupObservation);
                    recordGroupObservation(
                        sourceIndex,
                        groupObservation);
                    if (!outputMergerDetourInstalled.load(
                            std::memory_order_acquire) &&
                        !outputMergerInstallAttempted.load(
                            std::memory_order_acquire)) {
                        (void)installOutputMergerDetourIfReady();
                    }
                } catch (const std::exception& error) {
                    logging::error(
                        "Directional-shadow scope preparation contained a C++ exception: {}",
                        error.what());
                } catch (...) {
                    logging::error(
                        "Directional-shadow scope preparation contained an unknown C++ exception.");
                }
            }

            const ScopedDirectionalShadowCapture captureScope(
                sourceIndex,
                groupObservation);
            if (originalDirectionalShadowRender) {
                originalDirectionalShadowRender(
                    group,
                    commandContext,
                    cascadeMask,
                    renderMode);
            }
        }

        void hookDirectionalShadow0(
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            std::uintptr_t renderMode) noexcept
        {
            invokeDirectionalShadowHook(
                0,
                group,
                commandContext,
                cascadeMask,
                renderMode);
        }

        void hookDirectionalShadow1(
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            std::uintptr_t renderMode) noexcept
        {
            invokeDirectionalShadowHook(
                1,
                group,
                commandContext,
                cascadeMask,
                renderMode);
        }

        void hookDirectionalShadow2(
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            std::uintptr_t renderMode) noexcept
        {
            invokeDirectionalShadowHook(
                2,
                group,
                commandContext,
                cascadeMask,
                renderMode);
        }

        constexpr std::array<
            RenderDirectionalShadows,
            directionalShadowCallsiteCount>
            directionalShadowHooks{
                hookDirectionalShadow0,
                hookDirectionalShadow1,
                hookDirectionalShadow2
            };

        [[nodiscard]] bool rollbackAllCallPatches() noexcept
        {
            bool restored = true;
            for (std::size_t remaining = callPatches.size();
                 remaining > 0;
                 --remaining) {
                restored = callPatches[remaining - 1].rollback() && restored;
            }
            return restored;
        }
    }

    bool installShadowResourceDiagnostic() noexcept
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
            directionalShadowRenderTarget =
                moduleBase + directionalShadowRenderRva;
            if (!runtime::matchesProcessBytes(
                    directionalShadowRenderTarget,
                    directionalShadowRenderPrologue)) {
                logging::critical(
                    "FO4VR directional-shadow render identity gate failed; no callsite was patched.");
                return false;
            }

            for (std::size_t index = 0;
                 index < renderCallsites.size();
                 ++index) {
                const auto callsite = moduleBase + renderCallsiteRvas[index];
                renderCallsites[index] = callsite;
                const auto guarded =
                    callsite >= callsitePrefixSize &&
                    runtime::matchesProcessBytes(
                        callsite - callsitePrefixSize,
                        renderCallsiteBoundaries[index]) &&
                    runtime::callTargets(
                        callsite,
                        directionalShadowRenderTarget);
                if (!guarded) {
                    logging::critical(
                        "FO4VR directional-shadow callsite {} identity gate failed; no callsite was patched.",
                        index);
                    return false;
                }
                callPatches[index].configure(
                    callsite,
                    originalRenderCalls[index]);
            }

            originalDirectionalShadowRender =
                reinterpret_cast<RenderDirectionalShadows>(
                    directionalShadowRenderTarget);
            for (std::size_t index = 0;
                 index < renderCallsites.size();
                 ++index) {
                callPatches[index].markPotentiallyInstalled();
                const auto original =
                    F4SE::GetTrampoline().write_call<5>(
                        renderCallsites[index],
                        directionalShadowHooks[index]);
                const auto captured =
                    callPatches[index].captureInstalledBytes();
                if (original != directionalShadowRenderTarget ||
                    !captured) {
                    const auto restored = rollbackAllCallPatches();
                    if (!restored) {
                        logging::critical(
                            "Directional-shadow hooks could not be rolled back; retaining DLL residency.");
                    }
                    return false;
                }
            }

            captureRequested.store(true, std::memory_order_release);
            installed.store(true, std::memory_order_release);
            logging::info(
                "Installed guarded FO4VR directional-shadow resource diagnostic: target=0x{:X}, calls=[0x{:X},0x{:X},0x{:X}], scopedBindBudget={}.",
                directionalShadowRenderTarget,
                renderCallsites[0],
                renderCallsites[1],
                renderCallsites[2],
                maximumCaptureAttempts);
            return true;
        } catch (const std::exception& error) {
            const auto restored = rollbackAllCallPatches();
            logging::critical(
                "Directional-shadow hook installation threw an exception (restored={}): {}",
                restored,
                error.what());
        } catch (...) {
            const auto restored = rollbackAllCallPatches();
            logging::critical(
                "Directional-shadow hook installation threw an unknown exception (restored={}).",
                restored);
        }
        return false;
    }

    bool prepareShadowResourceDiagnostic() noexcept
    {
        if (!installed.load(std::memory_order_acquire) ||
            !captureRequested.load(std::memory_order_acquire)) {
            return false;
        }
        try {
            return installOutputMergerDetourIfReady();
        } catch (const std::exception& error) {
            logging::critical(
                "Output-merger diagnostic preparation contained a C++ exception: {}",
                error.what());
        } catch (...) {
            logging::critical(
                "Output-merger diagnostic preparation contained an unknown C++ exception.");
        }
        return false;
    }

    bool ownsShadowResourceDiagnosticHooks() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        const auto callsitesOwned = std::all_of(
            callPatches.begin(),
            callPatches.end(),
            [](const auto& patch) { return patch.ownsCode(); });
        const auto outputMergerOwned =
            !outputMergerDetourInstalled.load(
                std::memory_order_acquire) ||
            outputMergerDetourPatchOwned();
        return callsitesOwned && outputMergerOwned;
    }

    ShadowResourceDiagnosticSnapshot
        shadowResourceDiagnosticSnapshot() noexcept
    {
        ShadowResourceDiagnosticSnapshot result;
        {
            std::scoped_lock lock(captureMutex);
            result.groupReadable = lastGroupObservation.readable;
            result.lastSourceIndex = lastSourceIndex;
            result.lastGroup = lastGroupObservation.group;
            result.lastEntries = lastGroupObservation.entries;
            result.lastCascadeMask = lastGroupObservation.cascadeMask;
            result.lastCascadeCount =
                lastGroupObservation.cascadeCount;
            result.cascades = lastGroupObservation.cascades;
            result.uniqueResources = static_cast<std::uint32_t>(
                retainedResourceCount);
            for (std::size_t index = 0;
                 index < retainedResourceCount;
                 ++index) {
                result.resources[index] =
                    retainedResources[index].observation;
            }
        }

        std::scoped_lock lock(lifecycleMutex);
        result.installed = installed.load(std::memory_order_acquire);
        for (std::size_t index = 0;
             index < callPatches.size();
             ++index) {
            result.callOwned[index] = callPatches[index].ownsCode();
        }
        result.captureRequested = captureRequested.load(
            std::memory_order_acquire);
        result.qualified = qualified.load(std::memory_order_acquire);
        result.timedOut = timedOut.load(std::memory_order_acquire);
        result.outputMergerDetourInstalled =
            outputMergerDetourInstalled.load(std::memory_order_acquire);
        result.outputMergerDetourOwned =
            !result.outputMergerDetourInstalled ||
            outputMergerDetourPatchOwned();
        result.renderTarget = directionalShadowRenderTarget;
        result.outputMergerTarget = reinterpret_cast<std::uintptr_t>(
            outputMergerTarget);
        result.outputMergerPatch = reinterpret_cast<std::uintptr_t>(
            outputMergerPatch.patchAddress);
        result.callsites = renderCallsites;
        result.hookInvocations = hookInvocations.load(
            std::memory_order_relaxed);
        result.captureAttempts = captureAttempts.load(
            std::memory_order_relaxed);
        result.successfulCaptures = successfulCaptures.load(
            std::memory_order_relaxed);
        return result;
    }
}
