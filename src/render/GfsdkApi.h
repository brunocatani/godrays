#pragma once

#include <cstdint>
#include <filesystem>

struct ID3D11BlendState;
struct ID3D11DepthStencilView;
struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11RenderTargetView;
struct ID3D11ShaderResourceView;

namespace godrays::render
{
    struct GfsdkLightDesc;
    struct GfsdkMediumDesc;
    struct GfsdkPostProcessDesc;
    struct GfsdkShadowMapDesc;
    struct GfsdkViewerDesc;

    inline constexpr std::uint32_t gfsdkExpectedLibraryVersion = 0x00010002;
    inline constexpr std::uintmax_t gfsdkExpectedLibraryBytes = 348160;
    inline constexpr std::int32_t gfsdkSuccess = 0;

    using GfsdkGetVersion = std::int32_t (*)(std::uint32_t* version);
    using GfsdkOpenDx = std::int32_t (*)(
        std::uint32_t version,
        void** context,
        ID3D11Device* device,
        std::uint32_t flags,
        void* allocator);
    using GfsdkClose = std::int32_t (*)(void* context);
    using GfsdkBeginAccumulation = std::int32_t (*)(
        void* context,
        ID3D11DeviceContext* deviceContext,
        const GfsdkViewerDesc* viewer,
        ID3D11RenderTargetView* color,
        ID3D11ShaderResourceView* depth,
        const GfsdkMediumDesc* medium,
        float distanceScale,
        std::uint32_t technique,
        std::uint32_t bufferSize,
        bool enable,
        std::uint32_t quality);
    using GfsdkGetInternalDepth = std::int32_t (*)(
        void* context,
        ID3D11DepthStencilView** depth);
    using GfsdkRenderVolume = std::int32_t (*)(
        void* context,
        ID3D11DeviceContext* deviceContext,
        const GfsdkShadowMapDesc* shadowMap,
        ID3D11ShaderResourceView* shadow,
        const GfsdkLightDesc* light,
        float blend,
        float targetRaySize,
        std::uint32_t gridResolution,
        float bias);
    using GfsdkEndAccumulation = std::int32_t (*)(
        void* context,
        ID3D11DeviceContext* deviceContext);
    using GfsdkApplyLighting = std::int32_t (*)(
        void* context,
        ID3D11DeviceContext* deviceContext,
        ID3D11RenderTargetView* color,
        ID3D11ShaderResourceView* depth,
        const GfsdkPostProcessDesc* postProcess,
        std::uint32_t upsampleQuality,
        float blend,
        ID3D11BlendState* blendState);
    using GfsdkSetDebugMode = std::int32_t (*)(
        void* context,
        std::uint32_t mode);

    struct GfsdkApi
    {
        GfsdkGetVersion getVersion{};
        GfsdkOpenDx openDx{};
        GfsdkClose close{};
        GfsdkBeginAccumulation beginAccumulation{};
        GfsdkGetInternalDepth getInternalDepth{};
        GfsdkRenderVolume renderVolume{};
        GfsdkEndAccumulation endAccumulation{};
        GfsdkApplyLighting applyLighting{};
        GfsdkSetDebugMode setDebugMode{};

        [[nodiscard]] bool complete() const noexcept;
    };

    enum class GfsdkLibraryStatus : std::uint32_t
    {
        notLoaded,
        pathUnavailable,
        fileIdentityMismatch,
        loadFailed,
        exportsMissing,
        versionMismatch,
        loaded
    };

    class GfsdkLibrary
    {
    public:
        GfsdkLibrary() = default;
        ~GfsdkLibrary();

        GfsdkLibrary(const GfsdkLibrary&) = delete;
        GfsdkLibrary& operator=(const GfsdkLibrary&) = delete;
        GfsdkLibrary(GfsdkLibrary&&) = delete;
        GfsdkLibrary& operator=(GfsdkLibrary&&) = delete;

        [[nodiscard]] bool load() noexcept;
        void reset() noexcept;

        [[nodiscard]] const GfsdkApi& api() const noexcept;
        [[nodiscard]] GfsdkLibraryStatus status() const noexcept;
        [[nodiscard]] std::uint32_t version() const noexcept;
        [[nodiscard]] std::int32_t versionStatus() const noexcept;
        [[nodiscard]] std::uint32_t win32Error() const noexcept;
        [[nodiscard]] std::uintmax_t fileBytes() const noexcept;
        [[nodiscard]] const std::filesystem::path& path() const noexcept;

    private:
        void* module_{};
        GfsdkApi api_{};
        GfsdkLibraryStatus status_{ GfsdkLibraryStatus::notLoaded };
        std::uint32_t version_{};
        std::int32_t versionStatus_{};
        std::uint32_t win32Error_{};
        std::uintmax_t fileBytes_{};
        std::filesystem::path path_;
    };

    [[nodiscard]] const char* gfsdkLibraryStatusName(
        GfsdkLibraryStatus status) noexcept;
}
