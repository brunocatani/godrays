#include "PCH.h"

#include "render/GfsdkContextProbe.h"

#include "render/D3D11Bootstrap.h"
#include "render/GfsdkApi.h"
#include "support/Logger.h"

#include <d3d11.h>

namespace godrays::render
{
    namespace
    {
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

        [[nodiscard]] GfsdkContextProbeStatus probeStatusForLibrary(
            GfsdkLibraryStatus status) noexcept
        {
            switch (status) {
            case GfsdkLibraryStatus::pathUnavailable:
                return GfsdkContextProbeStatus::pathUnavailable;
            case GfsdkLibraryStatus::fileIdentityMismatch:
                return GfsdkContextProbeStatus::fileIdentityMismatch;
            case GfsdkLibraryStatus::exportsMissing:
                return GfsdkContextProbeStatus::exportsMissing;
            case GfsdkLibraryStatus::versionMismatch:
                return GfsdkContextProbeStatus::versionMismatch;
            case GfsdkLibraryStatus::loadFailed:
            case GfsdkLibraryStatus::notLoaded:
            case GfsdkLibraryStatus::loaded:
            default:
                return GfsdkContextProbeStatus::loadFailed;
            }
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

        GfsdkLibrary library;
        if (!library.load()) {
            observedLibraryVersion.store(
                library.version(),
                std::memory_order_relaxed);
            observedVersionStatus.store(
                library.versionStatus(),
                std::memory_order_relaxed);
            observedWin32Error.store(
                library.win32Error(),
                std::memory_order_relaxed);
            const auto status = probeStatusForLibrary(library.status());
            publishStatus(status, true, false);
            logging::error(
                "GFSDK feasibility probe rejected '{}': libraryStatus={}, size={} bytes, expected={} bytes, version=0x{:08X}/status={}, win32Error={}.",
                library.path().string(),
                gfsdkLibraryStatusName(library.status()),
                library.fileBytes(),
                gfsdkExpectedLibraryBytes,
                library.version(),
                library.versionStatus(),
                library.win32Error());
            probeRunning.store(false, std::memory_order_release);
            return false;
        }
        const auto& api = library.api();
        const auto libraryVersion = library.version();
        const auto versionStatus = library.versionStatus();
        observedLibraryVersion.store(libraryVersion, std::memory_order_relaxed);
        observedVersionStatus.store(versionStatus, std::memory_order_relaxed);

        void* firstContext{};
        void* secondContext{};
        const auto firstOpenStatus = api.openDx(
            gfsdkExpectedLibraryVersion,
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
                    api.close(firstContext),
                    std::memory_order_relaxed);
            }
            publishStatus(GfsdkContextProbeStatus::firstOpenFailed, true, false);
            probeRunning.store(false, std::memory_order_release);
            return false;
        }

        const auto secondOpenStatus = api.openDx(
            gfsdkExpectedLibraryVersion,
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
                    api.close(secondContext),
                    std::memory_order_relaxed);
            }
            observedFirstCloseStatus.store(
                api.close(firstContext),
                std::memory_order_relaxed);
            publishStatus(GfsdkContextProbeStatus::secondOpenFailed, true, false);
            probeRunning.store(false, std::memory_order_release);
            return false;
        }

        const auto aliased = firstContext == secondContext;
        const auto secondCloseStatus = api.close(secondContext);
        // Do not double-close an aliased opaque identity. Aliasing already
        // rejects independent eye-local ownership and the process is retained.
        const auto firstCloseStatus = aliased ?
            secondCloseStatus :
            api.close(firstContext);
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
