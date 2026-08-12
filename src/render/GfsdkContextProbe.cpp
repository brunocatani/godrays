#include "PCH.h"

#include "render/GfsdkContextProbe.h"

#include "render/D3D11Bootstrap.h"
#include "support/Logger.h"

#include <d3d11.h>

#include <array>
#include <filesystem>

namespace godrays::render
{
    namespace
    {
        constexpr std::uint32_t expectedLibraryVersion = 0x00010002;
        constexpr std::uintmax_t expectedLibraryBytes = 348160;
        constexpr wchar_t libraryFileName[] = L"GFSDK_GodraysLib.x64.dll";
        constexpr char getVersionExport[] =
            "?GFSDK_GodraysLib_GetVersion@@YA?AW4GFSDK_GodraysLib_Status@@PEAI@Z";
        constexpr char openDxExport[] =
            "?GFSDK_GodraysLib_OpenDX@@YA?AW4GFSDK_GodraysLib_Status@@IPEAPEAUGFSDK_GodraysLib_Ctx@@QEAUID3D11Device@@IPEAUgfsdk_new_delete_t@@@Z";
        constexpr char closeExport[] =
            "?GFSDK_GodraysLib_Close@@YA?AW4GFSDK_GodraysLib_Status@@PEAUGFSDK_GodraysLib_Ctx@@@Z";
        constexpr std::int32_t gfsdkSuccess = 0;

        using GetVersion = std::int32_t (*)(std::uint32_t* version);
        using OpenDx = std::int32_t (*)(
            std::uint32_t version,
            void** context,
            ID3D11Device* device,
            std::uint32_t flags,
            void* allocator);
        using Close = std::int32_t (*)(void* context);

        struct ModuleOwner
        {
            HMODULE value{};

            ~ModuleOwner()
            {
                if (value) {
                    (void)FreeLibrary(value);
                }
            }

            ModuleOwner(const ModuleOwner&) = delete;
            ModuleOwner& operator=(const ModuleOwner&) = delete;
            ModuleOwner() = default;
        };

        std::atomic_bool probeRunning{};
        std::atomic_bool probeAttempted{};
        std::atomic_bool probeCompleted{};
        std::atomic_bool probeSucceeded{};
        std::atomic_uint32_t probeStatus{
            static_cast<std::uint32_t>(GfsdkContextProbeStatus::notRun)
        };
        std::atomic_uint32_t observedLibraryVersion{};
        std::atomic_int32_t observedVersionStatus{};
        std::atomic_int32_t observedFirstOpenStatus{};
        std::atomic_int32_t observedSecondOpenStatus{};
        std::atomic_int32_t observedSecondCloseStatus{};
        std::atomic_int32_t observedFirstCloseStatus{};
        std::atomic_uint32_t observedWin32Error{};
        std::atomic_uintptr_t observedFirstContext{};
        std::atomic_uintptr_t observedSecondContext{};

        void publishStatus(
            GfsdkContextProbeStatus status,
            bool completed,
            bool succeeded) noexcept
        {
            probeStatus.store(
                static_cast<std::uint32_t>(status),
                std::memory_order_relaxed);
            probeSucceeded.store(succeeded, std::memory_order_relaxed);
            probeCompleted.store(completed, std::memory_order_release);
        }

        [[nodiscard]] std::filesystem::path gameRootLibraryPath() noexcept
        {
            std::array<wchar_t, 32768> executablePath{};
            const auto length = GetModuleFileNameW(
                nullptr,
                executablePath.data(),
                static_cast<DWORD>(executablePath.size()));
            if (length == 0 || length >= executablePath.size()) {
                observedWin32Error.store(
                    GetLastError(),
                    std::memory_order_relaxed);
                return {};
            }
            return std::filesystem::path(
                executablePath.data(),
                executablePath.data() + length).parent_path() /
                libraryFileName;
        }
    }

    bool runGfsdkContextProbe() noexcept
    {
        if (probeCompleted.load(std::memory_order_acquire)) {
            return probeSucceeded.load(std::memory_order_acquire);
        }
        auto* const device = capturedD3D11Device();
        if (!device) {
            publishStatus(
                GfsdkContextProbeStatus::deviceUnavailable,
                false,
                false);
            return false;
        }
        bool expectedRunning{};
        if (!probeRunning.compare_exchange_strong(
                expectedRunning,
                true,
                std::memory_order_acq_rel,
                std::memory_order_relaxed)) {
            return false;
        }
        probeAttempted.store(true, std::memory_order_release);

        const auto libraryPath = gameRootLibraryPath();
        if (libraryPath.empty()) {
            publishStatus(GfsdkContextProbeStatus::pathUnavailable, true, false);
            probeRunning.store(false, std::memory_order_release);
            return false;
        }

        std::error_code fileError;
        const auto fileBytes = std::filesystem::file_size(
            libraryPath,
            fileError);
        if (fileError || fileBytes != expectedLibraryBytes) {
            publishStatus(
                GfsdkContextProbeStatus::fileIdentityMismatch,
                true,
                false);
            logging::error(
                "GFSDK feasibility probe rejected '{}': size={} bytes, expected={} bytes, fileError={}",
                libraryPath.string(),
                fileError ? 0 : fileBytes,
                expectedLibraryBytes,
                fileError.value());
            probeRunning.store(false, std::memory_order_release);
            return false;
        }

        ModuleOwner module;
        module.value = LoadLibraryExW(
            libraryPath.c_str(),
            nullptr,
            LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
        if (!module.value) {
            observedWin32Error.store(GetLastError(), std::memory_order_relaxed);
            publishStatus(GfsdkContextProbeStatus::loadFailed, true, false);
            probeRunning.store(false, std::memory_order_release);
            return false;
        }

        const auto getVersion = reinterpret_cast<GetVersion>(
            GetProcAddress(module.value, getVersionExport));
        const auto openDx = reinterpret_cast<OpenDx>(
            GetProcAddress(module.value, openDxExport));
        const auto close = reinterpret_cast<Close>(
            GetProcAddress(module.value, closeExport));
        if (!getVersion || !openDx || !close) {
            observedWin32Error.store(GetLastError(), std::memory_order_relaxed);
            publishStatus(GfsdkContextProbeStatus::exportsMissing, true, false);
            probeRunning.store(false, std::memory_order_release);
            return false;
        }

        std::uint32_t libraryVersion{};
        const auto versionStatus = getVersion(&libraryVersion);
        observedLibraryVersion.store(libraryVersion, std::memory_order_relaxed);
        observedVersionStatus.store(versionStatus, std::memory_order_relaxed);
        if (versionStatus != gfsdkSuccess ||
            libraryVersion != expectedLibraryVersion) {
            publishStatus(GfsdkContextProbeStatus::versionMismatch, true, false);
            probeRunning.store(false, std::memory_order_release);
            return false;
        }

        void* firstContext{};
        void* secondContext{};
        const auto firstOpenStatus = openDx(
            expectedLibraryVersion,
            &firstContext,
            device,
            0,
            nullptr);
        observedFirstOpenStatus.store(
            firstOpenStatus,
            std::memory_order_relaxed);
        observedFirstContext.store(
            reinterpret_cast<std::uintptr_t>(firstContext),
            std::memory_order_relaxed);
        if (firstOpenStatus != gfsdkSuccess || !firstContext) {
            if (firstContext) {
                observedFirstCloseStatus.store(
                    close(firstContext),
                    std::memory_order_relaxed);
            }
            publishStatus(GfsdkContextProbeStatus::firstOpenFailed, true, false);
            probeRunning.store(false, std::memory_order_release);
            return false;
        }

        const auto secondOpenStatus = openDx(
            expectedLibraryVersion,
            &secondContext,
            device,
            0,
            nullptr);
        observedSecondOpenStatus.store(
            secondOpenStatus,
            std::memory_order_relaxed);
        observedSecondContext.store(
            reinterpret_cast<std::uintptr_t>(secondContext),
            std::memory_order_relaxed);
        if (secondOpenStatus != gfsdkSuccess || !secondContext) {
            if (secondContext) {
                observedSecondCloseStatus.store(
                    close(secondContext),
                    std::memory_order_relaxed);
            }
            observedFirstCloseStatus.store(
                close(firstContext),
                std::memory_order_relaxed);
            publishStatus(GfsdkContextProbeStatus::secondOpenFailed, true, false);
            probeRunning.store(false, std::memory_order_release);
            return false;
        }

        const auto aliased = firstContext == secondContext;
        const auto secondCloseStatus = close(secondContext);
        // Do not double-close an aliased opaque identity. Aliasing already
        // rejects independent eye-local ownership and the process is retained.
        const auto firstCloseStatus = aliased ?
            secondCloseStatus :
            close(firstContext);
        observedSecondCloseStatus.store(
            secondCloseStatus,
            std::memory_order_relaxed);
        observedFirstCloseStatus.store(
            firstCloseStatus,
            std::memory_order_relaxed);

        const auto status = aliased ?
            GfsdkContextProbeStatus::contextsAliased :
            (secondCloseStatus != gfsdkSuccess ||
                    firstCloseStatus != gfsdkSuccess ?
                GfsdkContextProbeStatus::closeFailed :
                GfsdkContextProbeStatus::succeeded);
        const auto succeeded = status == GfsdkContextProbeStatus::succeeded;
        publishStatus(status, true, succeeded);
        logging::info(
            "GFSDK dual-context feasibility probe: status={}, version=0x{:08X}/status={}, open=[{},{}], contexts=[0x{:X},0x{:X}], distinct={}, closeReverse=[{},{}]. No accumulation or frame rendering was entered.",
            gfsdkContextProbeStatusName(status),
            libraryVersion,
            versionStatus,
            firstOpenStatus,
            secondOpenStatus,
            reinterpret_cast<std::uintptr_t>(firstContext),
            reinterpret_cast<std::uintptr_t>(secondContext),
            !aliased,
            secondCloseStatus,
            firstCloseStatus);
        probeRunning.store(false, std::memory_order_release);
        return succeeded;
    }

    GfsdkContextProbeSnapshot gfsdkContextProbeSnapshot() noexcept
    {
        return {
            .attempted = probeAttempted.load(std::memory_order_acquire),
            .completed = probeCompleted.load(std::memory_order_acquire),
            .succeeded = probeSucceeded.load(std::memory_order_acquire),
            .status = static_cast<GfsdkContextProbeStatus>(
                probeStatus.load(std::memory_order_relaxed)),
            .libraryVersion = observedLibraryVersion.load(
                std::memory_order_relaxed),
            .versionStatus = observedVersionStatus.load(
                std::memory_order_relaxed),
            .firstOpenStatus = observedFirstOpenStatus.load(
                std::memory_order_relaxed),
            .secondOpenStatus = observedSecondOpenStatus.load(
                std::memory_order_relaxed),
            .secondCloseStatus = observedSecondCloseStatus.load(
                std::memory_order_relaxed),
            .firstCloseStatus = observedFirstCloseStatus.load(
                std::memory_order_relaxed),
            .win32Error = observedWin32Error.load(std::memory_order_relaxed),
            .firstContext = observedFirstContext.load(
                std::memory_order_relaxed),
            .secondContext = observedSecondContext.load(
                std::memory_order_relaxed)
        };
    }

    const char* gfsdkContextProbeStatusName(
        GfsdkContextProbeStatus status) noexcept
    {
        switch (status) {
        case GfsdkContextProbeStatus::notRun:
            return "not-run";
        case GfsdkContextProbeStatus::deviceUnavailable:
            return "device-unavailable";
        case GfsdkContextProbeStatus::pathUnavailable:
            return "path-unavailable";
        case GfsdkContextProbeStatus::fileIdentityMismatch:
            return "file-identity-mismatch";
        case GfsdkContextProbeStatus::loadFailed:
            return "load-failed";
        case GfsdkContextProbeStatus::exportsMissing:
            return "exports-missing";
        case GfsdkContextProbeStatus::versionMismatch:
            return "version-mismatch";
        case GfsdkContextProbeStatus::firstOpenFailed:
            return "first-open-failed";
        case GfsdkContextProbeStatus::secondOpenFailed:
            return "second-open-failed";
        case GfsdkContextProbeStatus::contextsAliased:
            return "contexts-aliased";
        case GfsdkContextProbeStatus::closeFailed:
            return "close-failed";
        case GfsdkContextProbeStatus::succeeded:
            return "succeeded";
        default:
            return "unknown";
        }
    }
}
