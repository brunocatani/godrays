#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <Windows.h>

namespace godrays::runtime
{
    template <std::size_t Size>
    [[nodiscard]] bool readProcessBytes(
        std::uintptr_t address,
        std::array<std::uint8_t, Size>& output) noexcept
    {
        SIZE_T bytesRead{};
        return address != 0 &&
            ReadProcessMemory(
                GetCurrentProcess(),
                reinterpret_cast<const void*>(address),
                output.data(),
                output.size(),
                &bytesRead) != FALSE &&
            bytesRead == output.size();
    }

    template <std::size_t Size>
    [[nodiscard]] bool matchesProcessBytes(
        std::uintptr_t address,
        const std::array<std::uint8_t, Size>& expected) noexcept
    {
        std::array<std::uint8_t, Size> observed{};
        return readProcessBytes(address, observed) && observed == expected;
    }

    [[nodiscard]] constexpr std::uintptr_t relativeCallTarget(
        std::uintptr_t callsite,
        std::int32_t displacement) noexcept
    {
        return static_cast<std::uintptr_t>(
            static_cast<std::intptr_t>(callsite + 5) + displacement);
    }

    [[nodiscard]] bool callTargets(
        std::uintptr_t callsite,
        std::uintptr_t expectedTarget) noexcept;
    [[nodiscard]] bool branchTargets(
        std::uintptr_t branchSite,
        std::uintptr_t expectedTarget) noexcept;

    class ExecutableRelativePatch final
    {
    public:
        void configure(
            std::uintptr_t callsite,
            const std::array<std::uint8_t, 5>& originalBytes) noexcept;
        void markPotentiallyInstalled() noexcept;
        [[nodiscard]] bool captureInstalledBytes() noexcept;
        [[nodiscard]] bool rollback() noexcept;
        [[nodiscard]] bool ownsCode() const noexcept;

    private:
        std::uintptr_t callsite_{};
        std::array<std::uint8_t, 5> originalBytes_{};
        std::array<std::uint8_t, 5> installedBytes_{};
        bool escaped_{};
    };

    using ExecutableCallPatch = ExecutableRelativePatch;
    using ExecutableBranchPatch = ExecutableRelativePatch;
}
