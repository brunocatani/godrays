#include "PCH.h"

#include "render/SunbeamsWorldFix.h"

#include "render/StereoCamera.h"
#include "render/SunbeamsProjectionPhase.h"
#include "render/SunbeamsProjectionModel.h"
#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <array>
#include <cmath>
#include <cstring>

namespace godrays::render
{
    namespace
    {
        // Fallout4VR.exe 1.2.72.0. The unpacked executable identifies the
        // E9 tail branch to the retained Sunbeams parameter writer at
        // 0x140D04A57 and the writer itself at 0x140D84FA0.
        constexpr std::uintptr_t sunbeamsWriterTailBranchRva = 0x00D04A57;
        constexpr std::uintptr_t sunbeamsWriterRva = 0x00D84FA0;
        constexpr std::uintptr_t skyRootPointerRva = 0x05B042C0;
        constexpr std::uintptr_t cameraProjectionOwnerPointerRva =
            0x05B043B8;
        constexpr std::uintptr_t worldToScreenDepthThresholdRva =
            0x02CBE838;
        constexpr std::uintptr_t imageSpaceManagerPointerRva = 0x068789E8;
        constexpr std::uintptr_t sunbeamsIntensityRva = 0x0689AC90;
        constexpr std::uintptr_t sunbeamsAvailabilityRva = 0x0689AC94;
        constexpr std::uintptr_t sunbeamsPositionRva = 0x0689AC98;
        constexpr std::uintptr_t sunbeamsGlareColorRva = 0x0689ACA0;

        constexpr std::array<std::uint8_t, 20> sunbeamsWriterIdentity{
            0x48, 0x83, 0xEC, 0x48,
            0x80, 0xB9, 0xD0, 0x01, 0x00, 0x00, 0x00,
            0x74, 0x0D,
            0x80, 0xB9, 0xD1, 0x01, 0x00, 0x00, 0x00
        };

        using SunbeamsWriter = void (*)(void* rendererState);

        std::mutex lifecycleMutex;
        std::mutex snapshotMutex;
        std::atomic<bool> installed{};
        std::atomic<std::uint64_t> invocations{};
        std::atomic<std::uint64_t> overrides{};
        std::atomic<std::uint64_t> rejectedSources{};
        std::atomic<std::uint64_t> rejectedProjections{};
        std::atomic<std::uint64_t> phaseTransitions{};
        std::uintptr_t moduleBase{};
        std::uintptr_t writerTailBranch{};
        std::uintptr_t writerTarget{};
        SunbeamsWriter originalWriter{};
        runtime::ExecutableBranchPatch branchPatch;
        std::array<float, 2> lastStableDirection{ 1.0f, 0.0f };
        bool lastStableDirectionValid{};
        SunbeamsProjectionPhaseLatch projectionPhaseLatch;
        SunbeamsWorldFixSnapshot latestSnapshot{};

        struct NativeCameraDepthObservation final
        {
            float depth{};
            float threshold{};
            bool sourceInFront{};
        };

        [[nodiscard]] bool validRendererState(
            const void* rendererState) noexcept
        {
            if (!rendererState) {
                return false;
            }
            const auto* bytes = static_cast<const std::uint8_t*>(
                rendererState);
            return !(bytes[0x1D0] != 0 && bytes[0x1D1] == 0) &&
                bytes[0x2A] == 0;
        }

        [[nodiscard]] bool captureSource(
            std::array<float, 3>& worldPosition,
            std::uintptr_t& sky) noexcept
        {
            const auto root = *reinterpret_cast<const std::uintptr_t*>(
                moduleBase + skyRootPointerRva);
            if (!root ||
                *reinterpret_cast<const std::uintptr_t*>(root + 0x58) != 0) {
                return false;
            }
            sky = *reinterpret_cast<const std::uintptr_t*>(root + 0x98);
            if (!sky) {
                return false;
            }
            const auto sourceOwner =
                *reinterpret_cast<const std::uintptr_t*>(sky + 0x80);
            if (!sourceOwner) {
                return false;
            }
            const auto sourceNode =
                *reinterpret_cast<const std::uintptr_t*>(sourceOwner + 0x18);
            if (!sourceNode) {
                return false;
            }
            std::memcpy(
                worldPosition.data(),
                reinterpret_cast<const void*>(sourceNode + 0xA0),
                sizeof(worldPosition));
            return sunbeams_projection_model::finiteValues(
                worldPosition.data(),
                worldPosition.size());
        }

        [[nodiscard]] bool captureNativeCameraDepth(
            const std::array<float, 3>& worldPosition,
            NativeCameraDepthObservation& observation) noexcept
        {
            // The verified FO4VR writer at 0x140D84FA0 passes this exact
            // camera pointer and threshold to the native projector at
            // 0x141C2D530. Its +0x190 plane is Bethesda's signed camera-front
            // test and is deliberately shared between both VR eyes.
            const auto cameraOwner =
                *reinterpret_cast<const std::uintptr_t*>(
                    moduleBase + cameraProjectionOwnerPointerRva);
            if (!cameraOwner) {
                return false;
            }
            const auto camera =
                *reinterpret_cast<const std::uintptr_t*>(
                    cameraOwner + 0x180);
            if (!camera) {
                return false;
            }

            std::array<float, 4> depthPlane{};
            std::memcpy(
                depthPlane.data(),
                reinterpret_cast<const void*>(camera + 0x190),
                sizeof(depthPlane));
            observation.threshold =
                *reinterpret_cast<const float*>(
                    moduleBase + worldToScreenDepthThresholdRva);
            observation.depth =
                worldPosition[0] * depthPlane[0] +
                worldPosition[1] * depthPlane[1] +
                worldPosition[2] * depthPlane[2] +
                depthPlane[3];
            if (!sunbeams_projection_model::finiteValues(
                    depthPlane.data(),
                    depthPlane.size()) ||
                !sunbeams_projection_model::finiteValues(
                    &observation.depth,
                    1) ||
                !sunbeams_projection_model::finiteValues(
                    &observation.threshold,
                    1)) {
                return false;
            }
            observation.sourceInFront =
                observation.depth > observation.threshold;
            return true;
        }

        [[nodiscard]] std::uint8_t* effectEnabledByte() noexcept
        {
            const auto manager =
                *reinterpret_cast<const std::uintptr_t*>(
                    moduleBase + imageSpaceManagerPointerRva);
            if (!manager) {
                return nullptr;
            }
            const auto effects =
                *reinterpret_cast<const std::uintptr_t*>(manager + 0x18);
            if (!effects) {
                return nullptr;
            }
            const auto sunbeamsEffect =
                *reinterpret_cast<const std::uintptr_t*>(effects + 0x10);
            return sunbeamsEffect ?
                reinterpret_cast<std::uint8_t*>(sunbeamsEffect + 8) :
                nullptr;
        }

        void publishCorrection(
            const SunbeamsProjectionResult& projection,
            const std::array<float, 3>& worldPosition,
            const std::uintptr_t sky,
            const NativeCameraDepthObservation& cameraDepth,
            const bool rearDirectionLocked) noexcept
        {
            auto* const effectEnabled = effectEnabledByte();
            if (!effectEnabled) {
                rejectedSources.fetch_add(1, std::memory_order_relaxed);
                return;
            }

            auto* const intensity = reinterpret_cast<float*>(
                moduleBase + sunbeamsIntensityRva);
            auto* const position = reinterpret_cast<float*>(
                moduleBase + sunbeamsPositionRva);
            *intensity = 1.0f;
            position[0] = projection.publishedLocalUv[0];
            position[1] = projection.publishedLocalUv[1];
            auto* const glare = reinterpret_cast<float*>(
                moduleBase + sunbeamsGlareColorRva);
            std::memcpy(
                glare,
                reinterpret_cast<const void*>(sky + 0x15C),
                sizeof(float) * 3);
            (void)InterlockedExchange8(
                reinterpret_cast<volatile char*>(effectEnabled),
                1);
            if (!projection.behindCamera ||
                !lastStableDirectionValid) {
                lastStableDirection = projection.stableDirection;
                lastStableDirectionValid = true;
            }

            std::unique_lock snapshotLock(
                snapshotMutex,
                std::try_to_lock);
            if (snapshotLock.owns_lock()) {
                latestSnapshot.sourceValid = true;
                latestSnapshot.projectionValid = true;
                latestSnapshot.behindCamera = projection.behindCamera;
                latestSnapshot.nativeCameraValid = true;
                latestSnapshot.nativeSourceInFront =
                    cameraDepth.sourceInFront;
                latestSnapshot.rearDirectionLocked =
                    rearDirectionLocked;
                latestSnapshot.nativeCameraDepth = cameraDepth.depth;
                latestSnapshot.nativeCameraDepthThreshold =
                    cameraDepth.threshold;
                latestSnapshot.sourceWorldPosition = worldPosition;
                latestSnapshot.eyeLocalUv = projection.eyeLocalUv;
                latestSnapshot.publishedLocalUv =
                    projection.publishedLocalUv;
            }
            overrides.fetch_add(1, std::memory_order_relaxed);
        }

        void hookSunbeamsWriter(void* rendererState) noexcept
        {
            const auto writer = originalWriter;
            if (writer) {
                writer(rendererState);
            }
            invocations.fetch_add(1, std::memory_order_relaxed);

            const auto* const availability =
                reinterpret_cast<const std::uint8_t*>(
                    moduleBase + sunbeamsAvailabilityRva);
            if (!availability || *availability == 0 ||
                !validRendererState(rendererState)) {
                return;
            }

            std::array<float, 3> worldPosition{};
            std::uintptr_t sky{};
            if (!captureSource(worldPosition, sky)) {
                std::unique_lock snapshotLock(
                    snapshotMutex,
                    std::try_to_lock);
                if (snapshotLock.owns_lock()) {
                    latestSnapshot.sourceValid = false;
                }
                rejectedSources.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            {
                std::unique_lock snapshotLock(
                    snapshotMutex,
                    std::try_to_lock);
                if (snapshotLock.owns_lock()) {
                    latestSnapshot.sourceValid = true;
                }
            }

            NativeCameraDepthObservation cameraDepth{};
            if (!captureNativeCameraDepth(worldPosition, cameraDepth)) {
                std::unique_lock snapshotLock(
                    snapshotMutex,
                    std::try_to_lock);
                if (snapshotLock.owns_lock()) {
                    latestSnapshot.nativeCameraValid = false;
                    latestSnapshot.projectionValid = false;
                }
                rejectedProjections.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            const auto wasRearLocked = projectionPhaseLatch.rearLocked();
            const auto phase =
                projectionPhaseLatch.observe(cameraDepth.sourceInFront);
            const auto rearDirectionLocked =
                phase == SunbeamsProjectionPhase::rearLocked;
            if (rearDirectionLocked != wasRearLocked) {
                phaseTransitions.fetch_add(1, std::memory_order_relaxed);
            }

            SunbeamsProjectionInput input{
                .worldPosition = worldPosition,
                .behindCameraFallbackDirection = lastStableDirection,
                .behindCameraFallbackValid = lastStableDirectionValid,
                .sourceBehindCamera = rearDirectionLocked
            };
            if (!captureSunbeamsProjectionEyes(input.eyes)) {
                std::unique_lock snapshotLock(
                    snapshotMutex,
                    std::try_to_lock);
                if (snapshotLock.owns_lock()) {
                    latestSnapshot.projectionValid = false;
                }
                rejectedProjections.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            const auto projection =
                sunbeams_projection_model::project(input);
            if (!projection.valid) {
                std::unique_lock snapshotLock(
                    snapshotMutex,
                    std::try_to_lock);
                if (snapshotLock.owns_lock()) {
                    latestSnapshot.projectionValid = false;
                }
                rejectedProjections.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            publishCorrection(
                projection,
                worldPosition,
                sky,
                cameraDepth,
                rearDirectionLocked);
        }
    }

    bool installSunbeamsWorldFix() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        if (installed.load(std::memory_order_acquire)) {
            return true;
        }

        moduleBase = reinterpret_cast<std::uintptr_t>(
            GetModuleHandleW(nullptr));
        writerTailBranch = moduleBase + sunbeamsWriterTailBranchRva;
        writerTarget = moduleBase + sunbeamsWriterRva;
        std::array<std::uint8_t, 5> originalBranch{};
        std::array<std::uint8_t, sunbeamsWriterIdentity.size()>
            observedWriter{};
        const auto writerReadable = moduleBase != 0 &&
            runtime::readProcessBytes(writerTarget, observedWriter);
        const auto writerMatches = writerReadable &&
            observedWriter == sunbeamsWriterIdentity;
        const auto branchReadable = moduleBase != 0 &&
            runtime::readProcessBytes(writerTailBranch, originalBranch);
        std::uintptr_t observedBranchTarget{};
        if (branchReadable && originalBranch[0] == 0xE9) {
            std::int32_t displacement{};
            std::memcpy(
                &displacement,
                originalBranch.data() + 1,
                sizeof(displacement));
            observedBranchTarget = runtime::relativeCallTarget(
                writerTailBranch,
                displacement);
        }
        const auto branchMatches = branchReadable &&
            runtime::branchTargets(writerTailBranch, writerTarget) &&
            observedBranchTarget == writerTarget;
        if (!moduleBase || !writerMatches || !branchMatches) {
            logging::critical(
                "FO4VR retained Sunbeams writer identity rejected: readable={}, match={}, address=0x{:X}, observed=[{:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X} {:02X}].",
                writerReadable,
                writerMatches,
                writerTarget,
                observedWriter[0],
                observedWriter[1],
                observedWriter[2],
                observedWriter[3],
                observedWriter[4],
                observedWriter[5],
                observedWriter[6],
                observedWriter[7],
                observedWriter[8],
                observedWriter[9],
                observedWriter[10],
                observedWriter[11],
                observedWriter[12],
                observedWriter[13],
                observedWriter[14],
                observedWriter[15],
                observedWriter[16],
                observedWriter[17],
                observedWriter[18],
                observedWriter[19]);
            logging::critical(
                "FO4VR retained Sunbeams tail-branch identity rejected: readable={}, directE9={}, match={}, address=0x{:X}, observed=[{:02X} {:02X} {:02X} {:02X} {:02X}], observedTarget=0x{:X}, expectedTarget=0x{:X}; no unknown hook was chained or overwritten.",
                branchReadable,
                branchReadable && originalBranch[0] == 0xE9,
                branchMatches,
                writerTailBranch,
                originalBranch[0],
                originalBranch[1],
                originalBranch[2],
                originalBranch[3],
                originalBranch[4],
                observedBranchTarget,
                writerTarget);
            return false;
        }

        originalWriter = reinterpret_cast<SunbeamsWriter>(writerTarget);
        branchPatch.configure(writerTailBranch, originalBranch);
        try {
            auto& trampoline = F4SE::GetTrampoline();
            branchPatch.markPotentiallyInstalled();
            const auto observedTarget = trampoline.write_branch<5>(
                writerTailBranch,
                hookSunbeamsWriter);
            if (observedTarget != writerTarget ||
                !branchPatch.captureInstalledBytes()) {
                const auto restored = branchPatch.rollback();
                logging::critical(
                    "FO4VR retained Sunbeams tail-branch hook returned an unexpected target; rollback={}",
                    restored);
                return false;
            }
        } catch (const std::exception& error) {
            const auto restored = branchPatch.rollback();
            logging::critical(
                "FO4VR retained Sunbeams writer hook installation failed (rollback={}): {}",
                restored,
                error.what());
            return false;
        } catch (...) {
            const auto restored = branchPatch.rollback();
            logging::critical(
                "FO4VR retained Sunbeams writer hook installation failed with an unknown exception (rollback={}).",
                restored);
            return false;
        }

        {
            std::scoped_lock snapshotLock(snapshotMutex);
            latestSnapshot.installed = true;
        }
        installed.store(true, std::memory_order_release);
        logging::info(
            "Installed guarded FO4VR retained Sunbeams stereo world-projection hook: tailBranch=0x{:X}, writer=0x{:X}.",
            writerTailBranch,
            writerTarget);
        return true;
    }

    bool ownsSunbeamsWorldFixHook() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        return branchPatch.ownsCode();
    }

    SunbeamsWorldFixSnapshot sunbeamsWorldFixSnapshot() noexcept
    {
        std::scoped_lock lock(lifecycleMutex, snapshotMutex);
        auto result = latestSnapshot;
        result.installed = installed.load(std::memory_order_acquire);
        result.branchOwned = branchPatch.ownsCode();
        result.invocations = invocations.load(std::memory_order_relaxed);
        result.overrides = overrides.load(std::memory_order_relaxed);
        result.rejectedSources = rejectedSources.load(
            std::memory_order_relaxed);
        result.rejectedProjections = rejectedProjections.load(
            std::memory_order_relaxed);
        result.phaseTransitions = phaseTransitions.load(
            std::memory_order_relaxed);
        return result;
    }
}
