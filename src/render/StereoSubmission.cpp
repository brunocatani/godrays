#include "PCH.h"

#include "render/StereoSubmission.h"

#include "render/StereoDiagnosticCompositor.h"
#include "support/Logger.h"

#include <array>
#include <cstring>

#include <d3d11.h>

namespace godrays::render
{
    namespace
    {
        constexpr std::uintptr_t submitStereoTextureRva = 0x1BABE90;
        constexpr std::uintptr_t fullSubmitCallsiteRva = 0x1D8DB22;
        constexpr std::uintptr_t specialSubmitCallsiteRva = 0x1D8DC25;
        constexpr std::size_t callsitePrefixSize = 10;

        constexpr std::array<std::uint8_t, 5> fullSubmitOriginalCall{
            0xE8, 0x69, 0xE3, 0xE1, 0xFF
        };
        constexpr std::array<std::uint8_t, 5> specialSubmitOriginalCall{
            0xE8, 0x66, 0xE2, 0xE1, 0xFF
        };
        constexpr std::array<std::uint8_t, 22> fullSubmitBoundary{
            0x03, 0xC9, 0x48, 0x8B, 0x8C, 0xCB, 0x68, 0x0A, 0x00, 0x00,
            0xE8, 0x69, 0xE3, 0xE1, 0xFF,
            0x80, 0x3D, 0x1A, 0xE0, 0xAF, 0x01, 0x00
        };
        constexpr std::array<std::uint8_t, 22> specialSubmitBoundary{
            0x03, 0xC9, 0x48, 0x8B, 0x8C, 0xCB, 0x68, 0x0A, 0x00, 0x00,
            0xE8, 0x66, 0xE2, 0xE1, 0xFF,
            0x80, 0x3D, 0x17, 0xDF, 0xAF, 0x01, 0x00
        };
        constexpr std::array<std::uint8_t, 16> submitStereoTexturePrologue{
            0x48, 0x89, 0x5C, 0x24, 0x08, 0x57, 0x48, 0x81,
            0xEC, 0x60, 0x01, 0x00, 0x00, 0x48, 0x8B, 0xF9
        };

        using SubmitStereoTexture = void (*)(ID3D11Texture2D* texture);

        std::mutex installMutex;
        std::atomic<bool> installed{};
        std::atomic<std::uint64_t> wrapperInvocations{};
        std::uintptr_t submitTarget{};
        std::uintptr_t fullCallsite{};
        std::uintptr_t specialCallsite{};
        SubmitStereoTexture originalSubmit{};
        std::array<std::uint8_t, 5> fullInstalledCall{};
        std::array<std::uint8_t, 5> specialInstalledCall{};
        bool fullPatchEscaped{};
        bool specialPatchEscaped{};

        template <std::size_t Size>
        [[nodiscard]] bool readBytes(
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
        [[nodiscard]] bool matchesBytes(
            std::uintptr_t address,
            const std::array<std::uint8_t, Size>& expected) noexcept
        {
            std::array<std::uint8_t, Size> observed{};
            return readBytes(address, observed) && observed == expected;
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
            std::uintptr_t expectedTarget) noexcept
        {
            std::array<std::uint8_t, 5> instruction{};
            if (!readBytes(callsite, instruction) || instruction[0] != 0xE8) {
                return false;
            }
            std::int32_t displacement{};
            std::memcpy(
                &displacement,
                instruction.data() + 1,
                sizeof(displacement));
            return relativeCallTarget(callsite, displacement) == expectedTarget;
        }

        template <std::size_t Size>
        [[nodiscard]] bool replaceOwnedBytes(
            std::uintptr_t address,
            const std::array<std::uint8_t, Size>& owned,
            const std::array<std::uint8_t, Size>& replacement) noexcept
        {
            if (!matchesBytes(address, owned)) {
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
                matchesBytes(address, replacement);
        }

        [[nodiscard]] bool ownsCallUnlocked(
            std::uintptr_t callsite,
            const std::array<std::uint8_t, 5>& installedCall,
            bool escaped) noexcept
        {
            if (!escaped) {
                return false;
            }
            const auto identityUnknown = std::all_of(
                installedCall.begin(),
                installedCall.end(),
                [](std::uint8_t value) { return value == 0; });
            return identityUnknown || matchesBytes(callsite, installedCall);
        }

        [[nodiscard]] bool rollbackFullCall() noexcept
        {
            if (!fullPatchEscaped) {
                return true;
            }
            if (std::all_of(
                    fullInstalledCall.begin(),
                    fullInstalledCall.end(),
                    [](std::uint8_t value) { return value == 0; })) {
                std::array<std::uint8_t, 5> observed{};
                if (!readBytes(fullCallsite, observed)) {
                    return false;
                }
                if (observed == fullSubmitOriginalCall) {
                    fullPatchEscaped = false;
                    return true;
                }
                fullInstalledCall = observed;
            }
            if (!replaceOwnedBytes(
                    fullCallsite,
                    fullInstalledCall,
                    fullSubmitOriginalCall)) {
                return false;
            }
            fullPatchEscaped = false;
            fullInstalledCall = {};
            return true;
        }

        [[nodiscard]] bool rollbackSpecialCall() noexcept
        {
            if (!specialPatchEscaped) {
                return true;
            }
            if (std::all_of(
                    specialInstalledCall.begin(),
                    specialInstalledCall.end(),
                    [](std::uint8_t value) { return value == 0; })) {
                std::array<std::uint8_t, 5> observed{};
                if (!readBytes(specialCallsite, observed)) {
                    return false;
                }
                if (observed == specialSubmitOriginalCall) {
                    specialPatchEscaped = false;
                    return true;
                }
                specialInstalledCall = observed;
            }
            if (!replaceOwnedBytes(
                    specialCallsite,
                    specialInstalledCall,
                    specialSubmitOriginalCall)) {
                return false;
            }
            specialPatchEscaped = false;
            specialInstalledCall = {};
            return true;
        }

        void hookSubmitStereoTexture(ID3D11Texture2D* texture) noexcept
        {
            wrapperInvocations.fetch_add(1, std::memory_order_relaxed);
            renderStereoDiagnostic(texture);
            if (originalSubmit) {
                originalSubmit(texture);
            }
        }

        [[nodiscard]] bool captureInstalledCall(
            std::uintptr_t callsite,
            const std::array<std::uint8_t, 5>& original,
            std::array<std::uint8_t, 5>& installedCall,
            bool& escaped) noexcept
        {
            // write_call has returned after mutating executable code. Retain
            // conservative ownership unless a subsequent read proves that the
            // original bytes are still present.
            escaped = true;
            if (!readBytes(callsite, installedCall)) {
                installedCall = {};
                return false;
            }
            if (installedCall == original) {
                installedCall = {};
                escaped = false;
                return false;
            }
            return installedCall[0] == 0xE8;
        }
    }

    bool installStereoSubmissionHooks() noexcept
    {
        std::scoped_lock lock(installMutex);
        if (installed.load(std::memory_order_acquire)) {
            return true;
        }
        if (!REL::Module::IsVR() ||
            REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72) {
            logging::critical(
                "Stereo submission hooks require Fallout4VR.exe 1.2.72.");
            return false;
        }

        try {
            const auto moduleBase = REL::Module::get().base();
            submitTarget = moduleBase + submitStereoTextureRva;
            fullCallsite = moduleBase + fullSubmitCallsiteRva;
            specialCallsite = moduleBase + specialSubmitCallsiteRva;
            const auto guarded =
                fullCallsite >= callsitePrefixSize &&
                specialCallsite >= callsitePrefixSize &&
                matchesBytes(
                    fullCallsite - callsitePrefixSize,
                    fullSubmitBoundary) &&
                matchesBytes(
                    specialCallsite - callsitePrefixSize,
                    specialSubmitBoundary) &&
                matchesBytes(
                    submitTarget,
                    submitStereoTexturePrologue) &&
                callTargets(fullCallsite, submitTarget) &&
                callTargets(specialCallsite, submitTarget);
            if (!guarded) {
                logging::critical(
                    "FO4VR stereo submission byte/target identity gate failed; no callsite was patched.");
                return false;
            }

            originalSubmit = reinterpret_cast<SubmitStereoTexture>(
                submitTarget);
            auto& trampoline = F4SE::GetTrampoline();
            fullPatchEscaped = true;
            const auto fullOriginal = trampoline.write_call<5>(
                fullCallsite,
                hookSubmitStereoTexture);
            const auto fullCaptured = captureInstalledCall(
                fullCallsite,
                fullSubmitOriginalCall,
                fullInstalledCall,
                fullPatchEscaped);
            if (fullOriginal != submitTarget || !fullCaptured) {
                const auto restored = rollbackFullCall();
                if (!restored) {
                    logging::critical(
                        "Full stereo submission hook returned an unexpected target and could not be rolled back; retaining DLL residency.");
                }
                return false;
            }

            specialPatchEscaped = true;
            const auto specialOriginal = trampoline.write_call<5>(
                specialCallsite,
                hookSubmitStereoTexture);
            const auto specialCaptured = captureInstalledCall(
                specialCallsite,
                specialSubmitOriginalCall,
                specialInstalledCall,
                specialPatchEscaped);
            if (specialOriginal != submitTarget || !specialCaptured) {
                const auto specialRestored = rollbackSpecialCall();
                const auto fullRestored = rollbackFullCall();
                if (!specialRestored || !fullRestored) {
                    logging::critical(
                        "Stereo submission hook transaction could not be fully rolled back; retaining DLL residency.");
                }
                return false;
            }

            installed.store(true, std::memory_order_release);
            logging::info(
                "Installed guarded FO4VR stereo submission hooks: full=0x{:X}, special=0x{:X}, original=0x{:X}.",
                fullCallsite,
                specialCallsite,
                submitTarget);
            return true;
        } catch (const std::exception& error) {
            const auto specialRestored = rollbackSpecialCall();
            const auto fullRestored = rollbackFullCall();
            logging::critical(
                "Stereo submission hook installation threw an exception (specialRestored={}, fullRestored={}): {}",
                specialRestored,
                fullRestored,
                error.what());
        } catch (...) {
            const auto specialRestored = rollbackSpecialCall();
            const auto fullRestored = rollbackFullCall();
            logging::critical(
                "Stereo submission hook installation threw an unknown exception (specialRestored={}, fullRestored={}).",
                specialRestored,
                fullRestored);
        }
        return false;
    }

    bool ownsStereoSubmissionHooks() noexcept
    {
        std::scoped_lock lock(installMutex);
        return ownsCallUnlocked(
                   fullCallsite,
                   fullInstalledCall,
                   fullPatchEscaped) ||
            ownsCallUnlocked(
                specialCallsite,
                specialInstalledCall,
                specialPatchEscaped);
    }

    StereoSubmissionSnapshot stereoSubmissionSnapshot() noexcept
    {
        std::scoped_lock lock(installMutex);
        return {
            .installed = installed.load(std::memory_order_acquire),
            .fullCallOwned = ownsCallUnlocked(
                fullCallsite,
                fullInstalledCall,
                fullPatchEscaped),
            .specialCallOwned = ownsCallUnlocked(
                specialCallsite,
                specialInstalledCall,
                specialPatchEscaped),
            .submitTarget = submitTarget,
            .fullCallsite = fullCallsite,
            .specialCallsite = specialCallsite,
            .wrapperInvocations = wrapperInvocations.load(
                std::memory_order_relaxed)
        };
    }
}
