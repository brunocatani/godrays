#include "PCH.h"

#include "runtime/ExecutableCallPatch.h"

#include <cstring>

namespace godrays::runtime
{
    namespace
    {
        [[nodiscard]] bool allZero(
            const std::array<std::uint8_t, 5>& bytes) noexcept
        {
            return std::all_of(
                bytes.begin(),
                bytes.end(),
                [](std::uint8_t value) { return value == 0; });
        }

        [[nodiscard]] bool replaceOwnedBytes(
            std::uintptr_t address,
            const std::array<std::uint8_t, 5>& owned,
            const std::array<std::uint8_t, 5>& replacement) noexcept
        {
            if (!matchesProcessBytes(address, owned)) {
                return false;
            }

            DWORD oldProtection{};
            auto* destination = reinterpret_cast<void*>(address);
            if (VirtualProtect(
                    destination,
                    replacement.size(),
                    PAGE_EXECUTE_READWRITE,
                    &oldProtection) == FALSE) {
                return false;
            }

            std::memcpy(destination, replacement.data(), replacement.size());
            const auto flushed = FlushInstructionCache(
                GetCurrentProcess(),
                destination,
                replacement.size()) != FALSE;
            DWORD ignored{};
            const auto protectionRestored = VirtualProtect(
                destination,
                replacement.size(),
                oldProtection,
                &ignored) != FALSE;
            return flushed && protectionRestored &&
                matchesProcessBytes(address, replacement);
        }
    }

    bool callTargets(
        std::uintptr_t callsite,
        std::uintptr_t expectedTarget) noexcept
    {
        std::array<std::uint8_t, 5> instruction{};
        if (!readProcessBytes(callsite, instruction) ||
            instruction[0] != 0xE8) {
            return false;
        }
        std::int32_t displacement{};
        std::memcpy(
            &displacement,
            instruction.data() + 1,
            sizeof(displacement));
        return relativeCallTarget(callsite, displacement) == expectedTarget;
    }

    bool branchTargets(
        const std::uintptr_t branchSite,
        const std::uintptr_t expectedTarget) noexcept
    {
        std::array<std::uint8_t, 5> instruction{};
        if (!readProcessBytes(branchSite, instruction) ||
            instruction[0] != 0xE9) {
            return false;
        }
        std::int32_t displacement{};
        std::memcpy(
            &displacement,
            instruction.data() + 1,
            sizeof(displacement));
        return relativeCallTarget(branchSite, displacement) ==
            expectedTarget;
    }

    void ExecutableRelativePatch::configure(
        std::uintptr_t callsite,
        const std::array<std::uint8_t, 5>& originalBytes) noexcept
    {
        callsite_ = callsite;
        originalBytes_ = originalBytes;
        installedBytes_ = {};
        escaped_ = false;
    }

    void ExecutableRelativePatch::markPotentiallyInstalled() noexcept
    {
        escaped_ = true;
        installedBytes_ = {};
    }

    bool ExecutableRelativePatch::captureInstalledBytes() noexcept
    {
        escaped_ = true;
        if (!readProcessBytes(callsite_, installedBytes_)) {
            installedBytes_ = {};
            return false;
        }
        if (installedBytes_ == originalBytes_) {
            installedBytes_ = {};
            escaped_ = false;
            return false;
        }
        const auto originalOpcode = originalBytes_[0];
        return (originalOpcode == 0xE8 || originalOpcode == 0xE9) &&
            installedBytes_[0] == originalOpcode;
    }

    bool ExecutableRelativePatch::rollback() noexcept
    {
        if (!escaped_) {
            return true;
        }
        if (allZero(installedBytes_)) {
            std::array<std::uint8_t, 5> observed{};
            if (!readProcessBytes(callsite_, observed)) {
                return false;
            }
            if (observed == originalBytes_) {
                escaped_ = false;
                return true;
            }
            installedBytes_ = observed;
        }

        const auto replaced = replaceOwnedBytes(
            callsite_,
            installedBytes_,
            originalBytes_);
        if (matchesProcessBytes(callsite_, originalBytes_)) {
            escaped_ = false;
            installedBytes_ = {};
        }
        return replaced;
    }

    bool ExecutableRelativePatch::ownsCode() const noexcept
    {
        if (!escaped_) {
            return false;
        }
        std::array<std::uint8_t, 5> observed{};
        if (!readProcessBytes(callsite_, observed)) {
            return true;
        }
        if (allZero(installedBytes_)) {
            return observed != originalBytes_;
        }
        return observed == installedBytes_;
    }
}
