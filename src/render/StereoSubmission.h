#pragma once

#include <cstdint>

namespace godrays::render
{
    struct StereoSubmissionSnapshot
    {
        bool installed{};
        bool fullCallOwned{};
        bool specialCallOwned{};
        std::uintptr_t submitTarget{};
        std::uintptr_t fullCallsite{};
        std::uintptr_t specialCallsite{};
        std::uint64_t wrapperInvocations{};
        bool submittedTargetCaptured{};
        std::uint32_t submittedTargetWidth{};
        std::uint32_t submittedTargetHeight{};
        std::uint32_t submittedTargetFormat{};
    };

    [[nodiscard]] bool installStereoSubmissionHooks() noexcept;
    [[nodiscard]] bool ownsStereoSubmissionHooks() noexcept;
    [[nodiscard]] StereoSubmissionSnapshot stereoSubmissionSnapshot() noexcept;
}
