#include "PCH.h"

#include "render/StereoSubmission.h"

#include "render/DepthResourceDiagnostic.h"
#include "render/StereoDiagnosticCompositor.h"
#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <array>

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

        enum class SubmittedTargetCaptureState : std::uint8_t
        {
            unavailable,
            capturing,
            captured
        };

        std::mutex installMutex;
        std::atomic<bool> installed{};
        std::atomic<std::uint64_t> wrapperInvocations{};
        std::atomic<SubmittedTargetCaptureState> submittedTargetCaptureState{
            SubmittedTargetCaptureState::unavailable
        };
        std::uint32_t submittedTargetWidth{};
        std::uint32_t submittedTargetHeight{};
        DXGI_FORMAT submittedTargetFormat = DXGI_FORMAT_UNKNOWN;
        std::uintptr_t submitTarget{};
        std::uintptr_t fullCallsite{};
        std::uintptr_t specialCallsite{};
        SubmitStereoTexture originalSubmit{};
        runtime::ExecutableCallPatch fullPatch;
        runtime::ExecutableCallPatch specialPatch;

        void captureSubmittedTargetIdentity(
            ID3D11Texture2D* texture) noexcept
        {
            if (!texture) {
                return;
            }

            auto expected = SubmittedTargetCaptureState::unavailable;
            if (!submittedTargetCaptureState.compare_exchange_strong(
                    expected,
                    SubmittedTargetCaptureState::capturing,
                    std::memory_order_acq_rel,
                    std::memory_order_acquire)) {
                return;
            }

            D3D11_TEXTURE2D_DESC description{};
            texture->GetDesc(&description);
            if (description.Width == 0 || description.Height == 0) {
                submittedTargetCaptureState.store(
                    SubmittedTargetCaptureState::unavailable,
                    std::memory_order_release);
                return;
            }

            submittedTargetWidth = description.Width;
            submittedTargetHeight = description.Height;
            submittedTargetFormat = description.Format;
            submittedTargetCaptureState.store(
                SubmittedTargetCaptureState::captured,
                std::memory_order_release);
        }

        void hookSubmitStereoTexture(ID3D11Texture2D* texture) noexcept
        {
            wrapperInvocations.fetch_add(1, std::memory_order_relaxed);
            captureSubmittedTargetIdentity(texture);
            noteSubmittedDepthTarget(texture);
            renderStereoDiagnostic(texture);
            if (originalSubmit) {
                originalSubmit(texture);
            }
            advanceDepthResourceFrame();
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
                runtime::matchesProcessBytes(
                    fullCallsite - callsitePrefixSize,
                    fullSubmitBoundary) &&
                runtime::matchesProcessBytes(
                    specialCallsite - callsitePrefixSize,
                    specialSubmitBoundary) &&
                runtime::matchesProcessBytes(
                    submitTarget,
                    submitStereoTexturePrologue) &&
                runtime::callTargets(fullCallsite, submitTarget) &&
                runtime::callTargets(specialCallsite, submitTarget);
            if (!guarded) {
                logging::critical(
                    "FO4VR stereo submission byte/target identity gate failed; no callsite was patched.");
                return false;
            }

            originalSubmit = reinterpret_cast<SubmitStereoTexture>(
                submitTarget);
            fullPatch.configure(fullCallsite, fullSubmitOriginalCall);
            specialPatch.configure(
                specialCallsite,
                specialSubmitOriginalCall);
            auto& trampoline = F4SE::GetTrampoline();

            fullPatch.markPotentiallyInstalled();
            const auto fullOriginal = trampoline.write_call<5>(
                fullCallsite,
                hookSubmitStereoTexture);
            const auto fullCaptured = fullPatch.captureInstalledBytes();
            if (fullOriginal != submitTarget || !fullCaptured) {
                const auto restored = fullPatch.rollback();
                if (!restored) {
                    logging::critical(
                        "Full stereo submission hook returned an unexpected target and could not be rolled back; retaining DLL residency.");
                }
                return false;
            }

            specialPatch.markPotentiallyInstalled();
            const auto specialOriginal = trampoline.write_call<5>(
                specialCallsite,
                hookSubmitStereoTexture);
            const auto specialCaptured = specialPatch.captureInstalledBytes();
            if (specialOriginal != submitTarget || !specialCaptured) {
                const auto specialRestored = specialPatch.rollback();
                const auto fullRestored = fullPatch.rollback();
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
            const auto specialRestored = specialPatch.rollback();
            const auto fullRestored = fullPatch.rollback();
            logging::critical(
                "Stereo submission hook installation threw an exception (specialRestored={}, fullRestored={}): {}",
                specialRestored,
                fullRestored,
                error.what());
        } catch (...) {
            const auto specialRestored = specialPatch.rollback();
            const auto fullRestored = fullPatch.rollback();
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
        return fullPatch.ownsCode() || specialPatch.ownsCode();
    }

    StereoSubmissionSnapshot stereoSubmissionSnapshot() noexcept
    {
        std::scoped_lock lock(installMutex);
        const auto targetCaptured =
            submittedTargetCaptureState.load(std::memory_order_acquire) ==
            SubmittedTargetCaptureState::captured;
        return {
            .installed = installed.load(std::memory_order_acquire),
            .fullCallOwned = fullPatch.ownsCode(),
            .specialCallOwned = specialPatch.ownsCode(),
            .submitTarget = submitTarget,
            .fullCallsite = fullCallsite,
            .specialCallsite = specialCallsite,
            .wrapperInvocations = wrapperInvocations.load(
                std::memory_order_relaxed),
            .submittedTargetCaptured = targetCaptured,
            .submittedTargetWidth =
                targetCaptured ? submittedTargetWidth : 0,
            .submittedTargetHeight =
                targetCaptured ? submittedTargetHeight : 0,
            .submittedTargetFormat = targetCaptured ?
                static_cast<std::uint32_t>(submittedTargetFormat) : 0
        };
    }
}
