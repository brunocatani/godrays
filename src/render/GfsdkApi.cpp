#include "PCH.h"

#include "render/GfsdkApi.h"

#include <array>

namespace godrays::render
{
    namespace
    {
        constexpr wchar_t libraryFileName[] = L"GFSDK_GodraysLib.x64.dll";
        constexpr char getVersionExport[] =
            "?GFSDK_GodraysLib_GetVersion@@YA?AW4GFSDK_GodraysLib_Status@@PEAI@Z";
        constexpr char openDxExport[] =
            "?GFSDK_GodraysLib_OpenDX@@YA?AW4GFSDK_GodraysLib_Status@@IPEAPEAUGFSDK_GodraysLib_Ctx@@QEAUID3D11Device@@IPEAUgfsdk_new_delete_t@@@Z";
        constexpr char closeExport[] =
            "?GFSDK_GodraysLib_Close@@YA?AW4GFSDK_GodraysLib_Status@@PEAUGFSDK_GodraysLib_Ctx@@@Z";
        constexpr char beginAccumulationExport[] =
            "?GFSDK_GodraysLib_BeginAccumulation@@YA?AW4GFSDK_GodraysLib_Status@@PEAUGFSDK_GodraysLib_Ctx@@PEAUID3D11DeviceContext@@PEBUGFSDK_GodraysLib_ViewerDesc@@PEAUID3D11RenderTargetView@@PEAUID3D11ShaderResourceView@@PEBUGFSDK_GodraysLib_MediumDesc@@MW4GFSDK_GodraysLib_Technique@@W4GFSDK_GodraysLib_BufferSize@@_NI@Z";
        constexpr char getInternalDepthExport[] =
            "?GFSDK_GodraysLib_GetInternalDepth@@YA?AW4GFSDK_GodraysLib_Status@@PEAUGFSDK_GodraysLib_Ctx@@PEAPEAUID3D11DepthStencilView@@@Z";
        constexpr char renderVolumeExport[] =
            "?GFSDK_GodraysLib_RenderVolume@@YA?AW4GFSDK_GodraysLib_Status@@PEAUGFSDK_GodraysLib_Ctx@@PEAUID3D11DeviceContext@@PEBUGFSDK_GodraysLib_ShadowMapDesc@@PEAUID3D11ShaderResourceView@@PEBUGFSDK_GodraysLib_LightDesc@@MMIM@Z";
        constexpr char endAccumulationExport[] =
            "?GFSDK_GodraysLib_EndAccumulation@@YA?AW4GFSDK_GodraysLib_Status@@PEAUGFSDK_GodraysLib_Ctx@@PEAUID3D11DeviceContext@@@Z";
        constexpr char applyLightingExport[] =
            "?GFSDK_GodraysLib_ApplyLighting@@YA?AW4GFSDK_GodraysLib_Status@@PEAUGFSDK_GodraysLib_Ctx@@PEAUID3D11DeviceContext@@PEAUID3D11RenderTargetView@@PEAUID3D11ShaderResourceView@@PEBUGFSDK_GodraysLib_PostProcessDesc@@W4GFSDK_GodraysLib_UpsampleQuality@@MPEAUID3D11BlendState@@@Z";
        constexpr char setDebugModeExport[] =
            "?GFSDK_GodraysLib_SetDebugMode@@YA?AW4GFSDK_GodraysLib_Status@@PEAUGFSDK_GodraysLib_Ctx@@I@Z";

        [[nodiscard]] std::filesystem::path gameRootLibraryPath(
            std::uint32_t& win32Error)
        {
            std::array<wchar_t, 32768> executablePath{};
            const auto length = GetModuleFileNameW(
                nullptr,
                executablePath.data(),
                static_cast<DWORD>(executablePath.size()));
            if (length == 0 || length >= executablePath.size()) {
                win32Error = GetLastError();
                return {};
            }
            return std::filesystem::path(
                executablePath.data(),
                executablePath.data() + length).parent_path() /
                libraryFileName;
        }

        template <class Function>
        [[nodiscard]] Function resolveExport(
            HMODULE module,
            const char* name) noexcept
        {
            return reinterpret_cast<Function>(GetProcAddress(module, name));
        }
    }

    bool GfsdkApi::complete() const noexcept
    {
        return getVersion && openDx && close && beginAccumulation &&
            getInternalDepth && renderVolume && endAccumulation &&
            applyLighting && setDebugMode;
    }

    GfsdkLibrary::~GfsdkLibrary()
    {
        reset();
    }

    bool GfsdkLibrary::load() noexcept
    {
        try {
            if (module_) {
                return status_ == GfsdkLibraryStatus::loaded && api_.complete();
            }
            reset();
            status_ = GfsdkLibraryStatus::notLoaded;
            version_ = 0;
            versionStatus_ = 0;
            win32Error_ = 0;
            fileBytes_ = 0;
            path_.clear();
            path_ = gameRootLibraryPath(win32Error_);
            if (path_.empty()) {
                status_ = GfsdkLibraryStatus::pathUnavailable;
                return false;
            }

            std::error_code fileError;
            fileBytes_ = std::filesystem::file_size(path_, fileError);
            if (fileError || fileBytes_ != gfsdkExpectedLibraryBytes) {
                status_ = GfsdkLibraryStatus::fileIdentityMismatch;
                return false;
            }

            auto* const module = LoadLibraryExW(
                path_.c_str(),
                nullptr,
                LOAD_LIBRARY_SEARCH_DLL_LOAD_DIR |
                    LOAD_LIBRARY_SEARCH_DEFAULT_DIRS);
            if (!module) {
                win32Error_ = GetLastError();
                status_ = GfsdkLibraryStatus::loadFailed;
                return false;
            }
            module_ = module;
            api_ = {
                .getVersion = resolveExport<GfsdkGetVersion>(
                    module, getVersionExport),
                .openDx = resolveExport<GfsdkOpenDx>(module, openDxExport),
                .close = resolveExport<GfsdkClose>(module, closeExport),
                .beginAccumulation = resolveExport<GfsdkBeginAccumulation>(
                    module, beginAccumulationExport),
                .getInternalDepth = resolveExport<GfsdkGetInternalDepth>(
                    module, getInternalDepthExport),
                .renderVolume = resolveExport<GfsdkRenderVolume>(
                    module, renderVolumeExport),
                .endAccumulation = resolveExport<GfsdkEndAccumulation>(
                    module, endAccumulationExport),
                .applyLighting = resolveExport<GfsdkApplyLighting>(
                    module, applyLightingExport),
                .setDebugMode = resolveExport<GfsdkSetDebugMode>(
                    module, setDebugModeExport)
            };
            if (!api_.complete()) {
                win32Error_ = GetLastError();
                status_ = GfsdkLibraryStatus::exportsMissing;
                reset();
                status_ = GfsdkLibraryStatus::exportsMissing;
                return false;
            }

            versionStatus_ = api_.getVersion(&version_);
            if (versionStatus_ != gfsdkSuccess ||
                version_ != gfsdkExpectedLibraryVersion) {
                status_ = GfsdkLibraryStatus::versionMismatch;
                reset();
                status_ = GfsdkLibraryStatus::versionMismatch;
                return false;
            }
            status_ = GfsdkLibraryStatus::loaded;
            return true;
        } catch (...) {
            win32Error_ = ERROR_UNHANDLED_EXCEPTION;
            status_ = GfsdkLibraryStatus::loadFailed;
            reset();
            status_ = GfsdkLibraryStatus::loadFailed;
            return false;
        }
    }

    void GfsdkLibrary::reset() noexcept
    {
        api_ = {};
        if (module_) {
            (void)FreeLibrary(static_cast<HMODULE>(module_));
            module_ = nullptr;
        }
        if (status_ == GfsdkLibraryStatus::loaded) {
            status_ = GfsdkLibraryStatus::notLoaded;
        }
    }

    const GfsdkApi& GfsdkLibrary::api() const noexcept
    {
        return api_;
    }

    GfsdkLibraryStatus GfsdkLibrary::status() const noexcept
    {
        return status_;
    }

    std::uint32_t GfsdkLibrary::version() const noexcept
    {
        return version_;
    }

    std::int32_t GfsdkLibrary::versionStatus() const noexcept
    {
        return versionStatus_;
    }

    std::uint32_t GfsdkLibrary::win32Error() const noexcept
    {
        return win32Error_;
    }

    std::uintmax_t GfsdkLibrary::fileBytes() const noexcept
    {
        return fileBytes_;
    }

    const std::filesystem::path& GfsdkLibrary::path() const noexcept
    {
        return path_;
    }

    const char* gfsdkLibraryStatusName(GfsdkLibraryStatus status) noexcept
    {
        switch (status) {
        case GfsdkLibraryStatus::notLoaded:
            return "not-loaded";
        case GfsdkLibraryStatus::pathUnavailable:
            return "path-unavailable";
        case GfsdkLibraryStatus::fileIdentityMismatch:
            return "file-identity-mismatch";
        case GfsdkLibraryStatus::loadFailed:
            return "load-failed";
        case GfsdkLibraryStatus::exportsMissing:
            return "exports-missing";
        case GfsdkLibraryStatus::versionMismatch:
            return "version-mismatch";
        case GfsdkLibraryStatus::loaded:
            return "loaded";
        default:
            return "unknown";
        }
    }
}
