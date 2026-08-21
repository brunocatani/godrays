#pragma once

#include <cstdint>

struct ID3D11Device;

namespace godrays::render
{
    struct GfsdkLateCompositeSnapshot
    {
        bool installed{};
        bool callOwned{};
        bool initialized{};
        bool initializationFailed{};
        std::uintptr_t callsite{};
        std::uintptr_t originalTarget{};
        std::uint64_t hookInvocations{};
        std::uint64_t frameAttempts{};
        std::uint64_t framesComposited{};
        std::uint64_t frameUnavailable{};
        std::uint64_t targetUnavailable{};
        std::uint64_t targetRejected{};
        std::uint64_t drawFailures{};
        std::uint32_t targetWidth{};
        std::uint32_t targetHeight{};
        std::uint32_t targetFormat{};
        std::int32_t lastResult{};
    };

    [[nodiscard]] bool prepareGfsdkLateComposite(
        ID3D11Device* device) noexcept;
    [[nodiscard]] bool installGfsdkLateCompositeHook() noexcept;
    [[nodiscard]] bool ownsGfsdkLateCompositeHook() noexcept;
    [[nodiscard]] GfsdkLateCompositeSnapshot
        gfsdkLateCompositeSnapshot() noexcept;
}
