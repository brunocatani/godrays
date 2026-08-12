#include "PCH.h"

#include "render/D3D11Bootstrap.h"
#include "render/ShadowResourceDiagnostic.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <dxgi.h>
#include <wrl/client.h>

#include <algorithm>
#include <cstddef>
#include <cstring>
#include <limits>

namespace godrays::render
{
    namespace
    {
        using Microsoft::WRL::ComPtr;
        using PointerCell = void* volatile*;
        using D3D11CreateDeviceAndSwapChainFunction = HRESULT(WINAPI*)(
            IDXGIAdapter*,
            D3D_DRIVER_TYPE,
            HMODULE,
            UINT,
            const D3D_FEATURE_LEVEL*,
            UINT,
            UINT,
            const DXGI_SWAP_CHAIN_DESC*,
            IDXGISwapChain**,
            ID3D11Device**,
            D3D_FEATURE_LEVEL*,
            ID3D11DeviceContext**);

        struct CapturedDeviceState
        {
            std::mutex mutex;
            ComPtr<ID3D11Device> device;
            ComPtr<ID3D11DeviceContext> immediateContext;
            ComPtr<IDXGISwapChain> swapChain;
            D3D_FEATURE_LEVEL featureLevel{};
            std::uint32_t renderWidth{};
            std::uint32_t renderHeight{};
        };

        struct CaptureSnapshot
        {
            std::uintptr_t device{};
            std::uintptr_t immediateContext{};
            std::uintptr_t swapChain{};
            std::uint32_t featureLevel{};
            std::uint32_t renderWidth{};
            std::uint32_t renderHeight{};
        };

        struct PatchOutcome
        {
            bool installed{};
            bool protectionRestored{};
        };

        std::atomic_bool deviceCreationImportInstalled{};
        std::atomic_bool importProtectionRestored{};
        std::atomic_bool deviceCaptured{};
        std::atomic_uint64_t deviceCreationCalls{};
        std::atomic_uint64_t successfulCaptures{};
        std::atomic_uint64_t additionalDevicesIgnored{};
        std::atomic_uint64_t failedDeviceCreations{};
        std::atomic_long lastDeviceCreationResult{ E_PENDING };
        std::atomic<ID3D11Device*> publishedDevice{};
        std::atomic<ID3D11DeviceContext*> publishedImmediateContext{};

        // These point into process-lifetime modules (Fallout4VR.exe and
        // d3d11.dll). They are published before the IAT ownership transfer and
        // are immutable afterward.
        std::atomic<PointerCell> deviceCreationImportCell{};
        std::atomic<void*> expectedExportFunction{};
        std::atomic<D3D11CreateDeviceAndSwapChainFunction>
            originalCreateDeviceAndSwapChain{};

        [[nodiscard]] CapturedDeviceState& capturedDeviceState() noexcept
        {
            static CapturedDeviceState state;
            return state;
        }

        [[nodiscard]] std::mutex& bootstrapInstallMutex() noexcept
        {
            static std::mutex mutex;
            return mutex;
        }

        [[nodiscard]] void* readPointerCell(PointerCell cell) noexcept
        {
            if (!cell) {
                return nullptr;
            }

            void* observed{};
            SIZE_T bytesRead{};
            if (!ReadProcessMemory(
                    GetCurrentProcess(),
                    const_cast<void**>(cell),
                    &observed,
                    sizeof(observed),
                    &bytesRead) ||
                bytesRead != sizeof(observed)) {
                return nullptr;
            }
            return observed;
        }

        [[nodiscard]] bool isExecutableAddress(const void* address) noexcept
        {
            if (!address) {
                return false;
            }

            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) !=
                sizeof(information) ||
                information.State != MEM_COMMIT ||
                (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }

            const auto protection = information.Protect & 0xFF;
            return protection == PAGE_EXECUTE ||
                protection == PAGE_EXECUTE_READ ||
                protection == PAGE_EXECUTE_READWRITE ||
                protection == PAGE_EXECUTE_WRITECOPY;
        }

        [[nodiscard]] HMODULE moduleForAddress(const void* address) noexcept
        {
            HMODULE module{};
            if (!address || !GetModuleHandleExW(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCWSTR>(address),
                    &module)) {
                return nullptr;
            }
            return module;
        }

        template <class T>
        [[nodiscard]] T* imagePointer(
            std::byte* image,
            std::size_t imageSize,
            std::uint32_t rva,
            std::size_t count = 1) noexcept
        {
            if (!image || count > std::numeric_limits<std::size_t>::max() /
                    sizeof(T)) {
                return nullptr;
            }
            const auto bytes = count * sizeof(T);
            if (rva > imageSize || bytes > imageSize - rva) {
                return nullptr;
            }
            return reinterpret_cast<T*>(image + rva);
        }

        [[nodiscard]] const char* imageString(
            std::byte* image,
            std::size_t imageSize,
            std::uint32_t rva) noexcept
        {
            if (!image || rva >= imageSize) {
                return nullptr;
            }
            const auto* value = reinterpret_cast<const char*>(image + rva);
            const auto remaining = imageSize - rva;
            return std::memchr(value, '\0', remaining) ? value : nullptr;
        }

        [[nodiscard]] PointerCell findMainModuleImport(
            const char* importedModule,
            const char* importedFunction) noexcept
        {
            if (!importedModule || !importedFunction) {
                return nullptr;
            }

            auto* image = reinterpret_cast<std::byte*>(GetModuleHandleW(nullptr));
            if (!image) {
                return nullptr;
            }

            MEMORY_BASIC_INFORMATION headerRegion{};
            if (VirtualQuery(image, &headerRegion, sizeof(headerRegion)) !=
                    sizeof(headerRegion) ||
                headerRegion.State != MEM_COMMIT ||
                headerRegion.RegionSize < sizeof(IMAGE_DOS_HEADER)) {
                return nullptr;
            }

            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) {
                return nullptr;
            }
            const auto ntOffset = static_cast<std::size_t>(dos->e_lfanew);
            if (ntOffset > headerRegion.RegionSize ||
                sizeof(IMAGE_NT_HEADERS64) >
                    headerRegion.RegionSize - ntOffset) {
                return nullptr;
            }

            const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS64*>(
                image + ntOffset);
            if (nt->Signature != IMAGE_NT_SIGNATURE ||
                nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC ||
                nt->OptionalHeader.NumberOfRvaAndSizes <=
                    IMAGE_DIRECTORY_ENTRY_IMPORT) {
                return nullptr;
            }

            const auto imageSize =
                static_cast<std::size_t>(nt->OptionalHeader.SizeOfImage);
            if (imageSize < nt->OptionalHeader.SizeOfHeaders ||
                imageSize < sizeof(IMAGE_DOS_HEADER)) {
                return nullptr;
            }

            const auto& importDirectory =
                nt->OptionalHeader.DataDirectory[IMAGE_DIRECTORY_ENTRY_IMPORT];
            if (!importDirectory.VirtualAddress ||
                importDirectory.Size < sizeof(IMAGE_IMPORT_DESCRIPTOR)) {
                return nullptr;
            }

            const auto descriptorCount =
                importDirectory.Size / sizeof(IMAGE_IMPORT_DESCRIPTOR);
            auto* descriptors = imagePointer<IMAGE_IMPORT_DESCRIPTOR>(
                image,
                imageSize,
                importDirectory.VirtualAddress,
                descriptorCount);
            if (!descriptors) {
                return nullptr;
            }

            PointerCell matchingCell{};
            for (std::size_t descriptorIndex = 0;
                 descriptorIndex < descriptorCount;
                 ++descriptorIndex) {
                const auto& descriptor = descriptors[descriptorIndex];
                if (!descriptor.Name) {
                    break;
                }

                const auto* moduleName =
                    imageString(image, imageSize, descriptor.Name);
                if (!moduleName ||
                    _stricmp(moduleName, importedModule) != 0) {
                    continue;
                }
                if (!descriptor.OriginalFirstThunk || !descriptor.FirstThunk) {
                    return nullptr;
                }
                if (descriptor.OriginalFirstThunk >= imageSize ||
                    descriptor.FirstThunk >= imageSize) {
                    return nullptr;
                }

                const auto nameThunkCapacity =
                    (imageSize - descriptor.OriginalFirstThunk) /
                    sizeof(IMAGE_THUNK_DATA64);
                const auto addressThunkCapacity =
                    (imageSize - descriptor.FirstThunk) /
                    sizeof(IMAGE_THUNK_DATA64);
                const auto thunkCount =
                    std::min(nameThunkCapacity, addressThunkCapacity);
                auto* nameThunks = imagePointer<IMAGE_THUNK_DATA64>(
                    image,
                    imageSize,
                    descriptor.OriginalFirstThunk,
                    thunkCount);
                auto* addressThunks = imagePointer<IMAGE_THUNK_DATA64>(
                    image,
                    imageSize,
                    descriptor.FirstThunk,
                    thunkCount);
                if (!thunkCount || !nameThunks || !addressThunks) {
                    return nullptr;
                }

                for (std::size_t thunkIndex = 0;
                     thunkIndex < thunkCount;
                     ++thunkIndex) {
                    const auto& nameThunk = nameThunks[thunkIndex];
                    if (!nameThunk.u1.AddressOfData) {
                        break;
                    }
                    if (IMAGE_SNAP_BY_ORDINAL64(nameThunk.u1.Ordinal) ||
                        nameThunk.u1.AddressOfData >
                            std::numeric_limits<std::uint32_t>::max()) {
                        continue;
                    }

                    const auto importRva = static_cast<std::uint32_t>(
                        nameThunk.u1.AddressOfData);
                    constexpr auto nameOffset =
                        offsetof(IMAGE_IMPORT_BY_NAME, Name);
                    if (importRva > imageSize ||
                        nameOffset > imageSize - importRva) {
                        return nullptr;
                    }
                    const auto* functionName = imageString(
                        image,
                        imageSize,
                        importRva + static_cast<std::uint32_t>(nameOffset));
                    if (!functionName ||
                        std::strcmp(functionName, importedFunction) != 0) {
                        continue;
                    }

                    auto* candidate = reinterpret_cast<PointerCell>(
                        &addressThunks[thunkIndex].u1.Function);
                    if (matchingCell && matchingCell != candidate) {
                        return nullptr;
                    }
                    matchingCell = candidate;
                }
            }
            return matchingCell;
        }

        [[nodiscard]] PatchOutcome patchPointer(
            PointerCell target,
            void* expected,
            void* replacement) noexcept
        {
            if (!target || !expected || !replacement ||
                readPointerCell(target) != expected) {
                return {};
            }

            DWORD oldProtection{};
            if (!VirtualProtect(
                    const_cast<void**>(target),
                    sizeof(void*),
                    PAGE_READWRITE,
                    &oldProtection)) {
                return {};
            }

            const auto* observed = InterlockedCompareExchangePointer(
                target,
                replacement,
                expected);
            if (observed != expected) {
                DWORD discardedProtection{};
                const auto restored = VirtualProtect(
                    const_cast<void**>(target),
                    sizeof(void*),
                    oldProtection,
                    &discardedProtection) != FALSE;
                return { .installed = false, .protectionRestored = restored };
            }

            DWORD discardedProtection{};
            if (VirtualProtect(
                    const_cast<void**>(target),
                    sizeof(void*),
                    oldProtection,
                    &discardedProtection)) {
                FlushInstructionCache(
                    GetCurrentProcess(),
                    const_cast<void**>(target),
                    sizeof(void*));
                return { .installed = true, .protectionRestored = true };
            }

            // A hook must never be reported as a clean failure while the IAT
            // still targets this DLL. Reacquire write access, roll back with a
            // compare/exchange, and re-check ownership. If rollback itself is
            // impossible, keep the DLL resident with the pass-through hook.
            DWORD rollbackProtection{};
            if (VirtualProtect(
                    const_cast<void**>(target),
                    sizeof(void*),
                    PAGE_READWRITE,
                    &rollbackProtection)) {
                (void)InterlockedCompareExchangePointer(
                    target,
                    expected,
                    replacement);
                DWORD ignoredProtection{};
                (void)VirtualProtect(
                    const_cast<void**>(target),
                    sizeof(void*),
                    oldProtection,
                    &ignoredProtection);
            }
            FlushInstructionCache(
                GetCurrentProcess(),
                const_cast<void**>(target),
                sizeof(void*));
            return {
                .installed = readPointerCell(target) == replacement,
                .protectionRestored = false
            };
        }

        void captureDevice(
            IDXGISwapChain* swapChain,
            ID3D11Device* device,
            ID3D11DeviceContext* immediateContext,
            const DXGI_SWAP_CHAIN_DESC* swapChainDescription,
            const D3D_FEATURE_LEVEL* selectedFeatureLevel) noexcept
        {
            auto& state = capturedDeviceState();
            std::scoped_lock lock(state.mutex);
            if (state.device) {
                additionalDevicesIgnored.fetch_add(1, std::memory_order_relaxed);
                logging::warn(
                    "Ignored an additional D3D11 device creation; the first verified renderer device retains diagnostic ownership.");
                return;
            }

            state.device = device;
            state.immediateContext = immediateContext;
            state.swapChain = swapChain;
            state.featureLevel = selectedFeatureLevel ?
                *selectedFeatureLevel :
                device->GetFeatureLevel();
            if (swapChainDescription) {
                state.renderWidth = swapChainDescription->BufferDesc.Width;
                state.renderHeight = swapChainDescription->BufferDesc.Height;
            }

            publishedDevice.store(state.device.Get(), std::memory_order_release);
            publishedImmediateContext.store(
                state.immediateContext.Get(),
                std::memory_order_release);
            successfulCaptures.fetch_add(1, std::memory_order_relaxed);
            deviceCaptured.store(true, std::memory_order_release);
            logging::info(
                "Captured Fallout4VR's D3D11 device/context through the verified creation import; featureLevel=0x{:X}, render={}x{}.",
                static_cast<std::uint32_t>(state.featureLevel),
                state.renderWidth,
                state.renderHeight);
        }

        [[nodiscard]] CaptureSnapshot capturedDeviceSnapshot() noexcept
        {
            auto& state = capturedDeviceState();
            std::scoped_lock lock(state.mutex);
            return {
                .device = reinterpret_cast<std::uintptr_t>(state.device.Get()),
                .immediateContext = reinterpret_cast<std::uintptr_t>(
                    state.immediateContext.Get()),
                .swapChain = reinterpret_cast<std::uintptr_t>(
                    state.swapChain.Get()),
                .featureLevel = static_cast<std::uint32_t>(state.featureLevel),
                .renderWidth = state.renderWidth,
                .renderHeight = state.renderHeight
            };
        }

        HRESULT WINAPI hookCreateDeviceAndSwapChain(
            IDXGIAdapter* adapter,
            D3D_DRIVER_TYPE driverType,
            HMODULE software,
            UINT flags,
            const D3D_FEATURE_LEVEL* featureLevels,
            UINT featureLevelCount,
            UINT sdkVersion,
            const DXGI_SWAP_CHAIN_DESC* swapChainDescription,
            IDXGISwapChain** swapChain,
            ID3D11Device** device,
            D3D_FEATURE_LEVEL* selectedFeatureLevel,
            ID3D11DeviceContext** immediateContext) noexcept
        {
            deviceCreationCalls.fetch_add(1, std::memory_order_relaxed);
            const auto original = originalCreateDeviceAndSwapChain.load(
                std::memory_order_acquire);
            if (!original) {
                lastDeviceCreationResult.store(E_UNEXPECTED);
                failedDeviceCreations.fetch_add(1, std::memory_order_relaxed);
                return E_UNEXPECTED;
            }

            const auto result = original(
                adapter,
                driverType,
                software,
                flags,
                featureLevels,
                featureLevelCount,
                sdkVersion,
                swapChainDescription,
                swapChain,
                device,
                selectedFeatureLevel,
                immediateContext);
            lastDeviceCreationResult.store(result, std::memory_order_relaxed);
            if (FAILED(result) || !device || !*device ||
                !immediateContext || !*immediateContext) {
                failedDeviceCreations.fetch_add(1, std::memory_order_relaxed);
                return result;
            }

            try {
                captureDevice(
                    swapChain ? *swapChain : nullptr,
                    *device,
                    *immediateContext,
                    swapChainDescription,
                    selectedFeatureLevel);
                // Shader creation begins immediately after this creation call
                // returns. Install the exact object-identity witness here so
                // no native DFLight pixel shader can predate interception.
                if (!prepareShadowResourceDiagnostic()) {
                    logging::critical(
                        "Early D3D11 shadow/pixel-shader witness installation failed; exact DFLight binding correlation remains fail-closed.");
                }
            } catch (const std::exception& error) {
                logging::error(
                    "D3D11 device capture failed after successful engine creation: {}",
                    error.what());
            } catch (...) {
                logging::error(
                    "D3D11 device capture failed after successful engine creation with an unknown exception.");
            }
            return result;
        }
    }

    bool installEarlyD3D11Bootstrap() noexcept
    {
        try {
            std::scoped_lock lock(bootstrapInstallMutex());
            if (deviceCreationImportInstalled.load(std::memory_order_acquire)) {
                return ownsD3D11CreationImport();
            }

            // Blind raw-disassembly audit, Fallout4VR.exe 1.2.72:
            // 0x1429929B2 is `jmp [0x142C4D3F0]`; its sole callsite at
            // 0x141D9C0B8 prepares the complete D3D11 creation contract and
            // publishes the returned device/context. Runtime code still
            // resolves the import structurally and never depends on those VAs.
            auto* import = findMainModuleImport(
                "d3d11.dll",
                "D3D11CreateDeviceAndSwapChain");
            const auto d3d11 = GetModuleHandleW(L"d3d11.dll");
            const auto exported = d3d11 ? GetProcAddress(
                d3d11,
                "D3D11CreateDeviceAndSwapChain") : nullptr;
            auto* exportedFunction = reinterpret_cast<void*>(exported);
            const auto currentImport = readPointerCell(import);
            if (!import || !exportedFunction ||
                currentImport != exportedFunction ||
                !isExecutableAddress(exportedFunction) ||
                moduleForAddress(exportedFunction) != d3d11) {
                logging::critical(
                    "Fallout4VR D3D11 creation-import identity gate failed (cell=0x{:X}, current=0x{:X}, expected=0x{:X}); another hook owner or an unsupported binary is present.",
                    reinterpret_cast<std::uintptr_t>(import),
                    reinterpret_cast<std::uintptr_t>(currentImport),
                    reinterpret_cast<std::uintptr_t>(exportedFunction));
                return false;
            }

            deviceCreationImportCell.store(import, std::memory_order_release);
            expectedExportFunction.store(
                exportedFunction,
                std::memory_order_release);
            originalCreateDeviceAndSwapChain.store(
                reinterpret_cast<D3D11CreateDeviceAndSwapChainFunction>(
                    exportedFunction),
                std::memory_order_release);
            const auto outcome = patchPointer(
                import,
                exportedFunction,
                reinterpret_cast<void*>(&hookCreateDeviceAndSwapChain));
            importProtectionRestored.store(
                outcome.protectionRestored,
                std::memory_order_release);
            if (!outcome.installed) {
                originalCreateDeviceAndSwapChain.store(
                    nullptr,
                    std::memory_order_release);
                expectedExportFunction.store(nullptr, std::memory_order_release);
                deviceCreationImportCell.store(nullptr, std::memory_order_release);
                logging::critical(
                    "Fallout4VR D3D11 creation-import patch failed cleanly; no hook ownership was retained.");
                return false;
            }

            deviceCreationImportInstalled.store(true, std::memory_order_release);
            if (!outcome.protectionRestored) {
                logging::critical(
                    "D3D11 import ownership transferred but page protection restoration failed; the pass-through hook remains resident to prevent a dangling IAT target.");
            }
            logging::info(
                "Installed exact D3D11CreateDeviceAndSwapChain import hook (cell=0x{:X}, original=0x{:X}).",
                reinterpret_cast<std::uintptr_t>(import),
                reinterpret_cast<std::uintptr_t>(exportedFunction));
            return true;
        } catch (const std::exception& error) {
            logging::critical(
                "D3D11 bootstrap installation threw an exception: {}",
                error.what());
        } catch (...) {
            logging::critical(
                "D3D11 bootstrap installation threw an unknown exception.");
        }

        const auto owned = ownsD3D11CreationImport();
        if (owned) {
            deviceCreationImportInstalled.store(true, std::memory_order_release);
            logging::critical(
                "D3D11 bootstrap exception occurred after ownership transfer; retaining the pass-through hook and DLL residency.");
        }
        return owned;
    }

    bool ownsD3D11CreationImport() noexcept
    {
        const auto* hook = reinterpret_cast<void*>(&hookCreateDeviceAndSwapChain);
        const auto import = deviceCreationImportCell.load(
            std::memory_order_acquire);
        return import && readPointerCell(import) == hook;
    }

    ID3D11Device* capturedD3D11Device() noexcept
    {
        return publishedDevice.load(std::memory_order_acquire);
    }

    ID3D11DeviceContext* capturedD3D11Context() noexcept
    {
        return publishedImmediateContext.load(std::memory_order_acquire);
    }

    D3D11BootstrapSnapshot d3d11BootstrapSnapshot() noexcept
    {
        const auto capture = capturedDeviceSnapshot();
        return {
            .importInstalled = deviceCreationImportInstalled.load(
                std::memory_order_acquire),
            .importOwned = ownsD3D11CreationImport(),
            .importProtectionRestored = importProtectionRestored.load(
                std::memory_order_acquire),
            .deviceCaptured = deviceCaptured.load(std::memory_order_acquire),
            .deviceCreationCalls = deviceCreationCalls.load(
                std::memory_order_relaxed),
            .successfulCaptures = successfulCaptures.load(
                std::memory_order_relaxed),
            .additionalDevicesIgnored = additionalDevicesIgnored.load(
                std::memory_order_relaxed),
            .failedDeviceCreations = failedDeviceCreations.load(
                std::memory_order_relaxed),
            .importCell = reinterpret_cast<std::uintptr_t>(
                deviceCreationImportCell.load(std::memory_order_acquire)),
            .expectedExport = reinterpret_cast<std::uintptr_t>(
                expectedExportFunction.load(std::memory_order_acquire)),
            .device = capture.device,
            .immediateContext = capture.immediateContext,
            .swapChain = capture.swapChain,
            .featureLevel = capture.featureLevel,
            .renderWidth = capture.renderWidth,
            .renderHeight = capture.renderHeight,
            .lastResult = lastDeviceCreationResult.load(
                std::memory_order_relaxed)
        };
    }
}
