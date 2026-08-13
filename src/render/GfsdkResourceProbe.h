#pragma once

#include "render/GfsdkApi.h"

#include <array>
#include <cstdint>
#include <limits>

struct ID3D11Device;
struct ID3D11DeviceContext;

namespace godrays::render
{
    struct GfsdkMediumDescAssembly;
    struct GfsdkViewerDescPair;

    inline constexpr std::int32_t gfsdkProbeCallNotIssued =
        (std::numeric_limits<std::int32_t>::min)();

    enum class GfsdkResourceProbeStatus : std::uint32_t
    {
        notPrepared,
        inputsUnavailable,
        deviceUnavailable,
        libraryUnavailable,
        firstOpenFailed,
        secondOpenFailed,
        contextsAliased,
        resourceCreationFailed,
        stateIsolationUnavailable,
        prepared,
        firstBeginFailed,
        firstDepthFailed,
        firstEndFailed,
        secondBeginFailed,
        secondDepthFailed,
        secondEndFailed,
        internalDepthInvalid,
        internalDepthAliased,
        closeFailed,
        succeeded
    };

    struct GfsdkResourceProbeEyeSnapshot
    {
        std::int32_t beginStatus{ gfsdkProbeCallNotIssued };
        std::int32_t getDepthStatus{ gfsdkProbeCallNotIssued };
        std::int32_t endStatus{ gfsdkProbeCallNotIssued };
        std::uintptr_t context{};
        std::uintptr_t internalDepthView{};
        std::uintptr_t internalDepthResource{};
        std::uint32_t viewerWidth{};
        std::uint32_t viewerHeight{};
        std::uint32_t depthViewFormat{};
        std::uint32_t depthViewDimension{};
        std::uint32_t textureWidth{};
        std::uint32_t textureHeight{};
        std::uint32_t textureMipLevels{};
        std::uint32_t textureArraySize{};
        std::uint32_t textureFormat{};
        std::uint32_t textureBindFlags{};
        std::uint32_t textureSampleCount{};
        bool internalDepthValid{};
    };

    struct GfsdkResourceProbeSnapshot
    {
        bool staged{};
        bool prepared{};
        bool attempted{};
        bool completed{};
        bool succeeded{};
        bool reportQueued{};
        bool reportCompleted{};
        std::uint64_t reportQueueFailures{};
        GfsdkResourceProbeStatus status{
            GfsdkResourceProbeStatus::notPrepared
        };
        GfsdkLibraryStatus libraryStatus{ GfsdkLibraryStatus::notLoaded };
        std::uint32_t libraryVersion{};
        std::int32_t libraryVersionStatus{};
        std::uint32_t libraryWin32Error{};
        std::int32_t resourceCreationResult{};
        std::int32_t stateIsolationResult{};
        bool stateIsolationReady{};
        std::array<std::int32_t, 2> openStatus{
            gfsdkProbeCallNotIssued,
            gfsdkProbeCallNotIssued
        };
        std::array<std::int32_t, 2> closeStatus{
            gfsdkProbeCallNotIssued,
            gfsdkProbeCallNotIssued
        };
        std::array<GfsdkResourceProbeEyeSnapshot, 2> eyes{};
    };

    void stageGfsdkResourceProbe(
        const GfsdkViewerDescPair& viewers,
        const GfsdkMediumDescAssembly& medium) noexcept;
    [[nodiscard]] bool prepareGfsdkResourceProbe(
        ID3D11Device* device) noexcept;
    [[nodiscard]] bool runGfsdkResourceProbeOnRendererThread(
        ID3D11DeviceContext* context) noexcept;
    [[nodiscard]] GfsdkResourceProbeSnapshot
        gfsdkResourceProbeSnapshot() noexcept;
    [[nodiscard]] const char* gfsdkResourceProbeStatusName(
        GfsdkResourceProbeStatus status) noexcept;
}
