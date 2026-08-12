#pragma once

#include <cstdint>

namespace godrays::render
{
    enum class GfsdkContextProbeStatus : std::uint32_t
    {
        notRun,
        deviceUnavailable,
        pathUnavailable,
        fileIdentityMismatch,
        loadFailed,
        exportsMissing,
        versionMismatch,
        firstOpenFailed,
        secondOpenFailed,
        contextsAliased,
        closeFailed,
        succeeded
    };

    struct GfsdkContextProbeSnapshot
    {
        bool attempted{};
        bool completed{};
        bool succeeded{};
        GfsdkContextProbeStatus status{ GfsdkContextProbeStatus::notRun };
        std::uint32_t libraryVersion{};
        std::int32_t versionStatus{};
        std::int32_t firstOpenStatus{};
        std::int32_t secondOpenStatus{};
        std::int32_t secondCloseStatus{};
        std::int32_t firstCloseStatus{};
        std::uint32_t win32Error{};
        std::uintptr_t firstContext{};
        std::uintptr_t secondContext{};
    };

    [[nodiscard]] bool runGfsdkContextProbe() noexcept;
    [[nodiscard]] GfsdkContextProbeSnapshot gfsdkContextProbeSnapshot() noexcept;
    [[nodiscard]] const char* gfsdkContextProbeStatusName(
        GfsdkContextProbeStatus status) noexcept;
}
