#include "PCH.h"

#include "render/SunbeamsWorldFix.h"

#include "render/StereoCamera.h"
#include "render/SunbeamsProjectionModel.h"
#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <array>
#include <bit>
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
        constexpr std::uintptr_t imageSpaceManagerPointerRva = 0x068789E8;
        constexpr std::uintptr_t sunbeamsIntensityRva = 0x0689AC90;
        constexpr std::uintptr_t sunbeamsAvailabilityRva = 0x0689AC94;
        constexpr std::uintptr_t sunbeamsPositionRva = 0x0689AC98;
        constexpr std::uintptr_t sunbeamsGlareColorRva = 0x0689ACA0;
        constexpr std::uint32_t sustainedRearReportFrameCount = 60;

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
        std::atomic<std::uint64_t> rearLineReferenceBits{};
        std::atomic<std::uint32_t> rearFrameStreak{};
        std::atomic<bool> sustainedRearReportQueued{};
        std::atomic<bool> sustainedRearReportCompleted{};
        std::atomic<std::uint64_t> sustainedRearReportQueueFailures{};
        std::uintptr_t moduleBase{};
        std::uintptr_t writerTailBranch{};
        std::uintptr_t writerTarget{};
        SunbeamsWriter originalWriter{};
        runtime::ExecutableBranchPatch branchPatch;
        SunbeamsWorldFixSnapshot latestSnapshot{};

        [[nodiscard]] std::uint64_t packLineDirection(
            const std::array<float, 2>& direction) noexcept
        {
            const auto first = std::bit_cast<std::uint32_t>(direction[0]);
            const auto second = std::bit_cast<std::uint32_t>(direction[1]);
            return static_cast<std::uint64_t>(first) |
                (static_cast<std::uint64_t>(second) << 32);
        }

        [[nodiscard]] bool loadRearLineReference(
            std::array<float, 2>& direction) noexcept
        {
            const auto packed = rearLineReferenceBits.load(
                std::memory_order_acquire);
            if (packed == 0) {
                direction = {};
                return false;
            }
            direction = {
                std::bit_cast<float>(
                    static_cast<std::uint32_t>(packed)),
                std::bit_cast<float>(
                    static_cast<std::uint32_t>(packed >> 32))
            };
            return sunbeams_projection_model::finiteValues(
                direction.data(),
                direction.size());
        }

        DWORD WINAPI reportSustainedRearProjection(void*) noexcept
        {
            sustainedRearReportCompleted.store(
                true,
                std::memory_order_release);
            const auto snapshot = sunbeamsWorldFixSnapshot();
            logging::info(
                "Retained Sunbeams sustained-rear projection: rear={}, directional={}, frames={}, world=[{},{},{}], center=[{},{},{}], worldDirection=[{},{},{}], lineDirection=[{},{}], projectiveW=[shared={},eye0={},eye1={}], negativeW=[{},{}], frontEyeUv=[[{},{}],[{},{}]], sunParams=[{},{}].",
                snapshot.rearFacing,
                snapshot.directionalSampling,
                snapshot.rearFrameStreak,
                snapshot.sourceWorldPosition[0],
                snapshot.sourceWorldPosition[1],
                snapshot.sourceWorldPosition[2],
                snapshot.stereoCenterOrigin[0],
                snapshot.stereoCenterOrigin[1],
                snapshot.stereoCenterOrigin[2],
                snapshot.sourceWorldDirection[0],
                snapshot.sourceWorldDirection[1],
                snapshot.sourceWorldDirection[2],
                snapshot.stableLineDirection[0],
                snapshot.stableLineDirection[1],
                snapshot.sharedProjectiveW,
                snapshot.eyeProjectiveW[0],
                snapshot.eyeProjectiveW[1],
                snapshot.negativeProjectiveW[0],
                snapshot.negativeProjectiveW[1],
                snapshot.frontEyeLocalUv[0][0],
                snapshot.frontEyeLocalUv[0][1],
                snapshot.frontEyeLocalUv[1][0],
                snapshot.frontEyeLocalUv[1][1],
                snapshot.publishedSunParams[0],
                snapshot.publishedSunParams[1]);
            return 0;
        }

        void queueSustainedRearProjectionReport() noexcept
        {
            bool expected = false;
            if (!sustainedRearReportQueued.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel,
                    std::memory_order_relaxed)) {
                return;
            }
            if (!QueueUserWorkItem(
                    reportSustainedRearProjection,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                sustainedRearReportQueueFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                sustainedRearReportQueued.store(
                    false,
                    std::memory_order_release);
            }
        }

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
            const std::uintptr_t sky) noexcept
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
            position[0] = projection.publishedSunParams[0];
            position[1] = projection.publishedSunParams[1];
            auto* const glare = reinterpret_cast<float*>(
                moduleBase + sunbeamsGlareColorRva);
            std::memcpy(
                glare,
                reinterpret_cast<const void*>(sky + 0x15C),
                sizeof(float) * 3);
            (void)InterlockedExchange8(
                reinterpret_cast<volatile char*>(effectEnabled),
                1);

            if (projection.lineReferenceValid) {
                rearLineReferenceBits.store(
                    packLineDirection(projection.stableLineDirection),
                    std::memory_order_release);
            }

            bool snapshotPublished{};
            {
                std::unique_lock snapshotLock(
                    snapshotMutex,
                    std::try_to_lock);
                if (snapshotLock.owns_lock()) {
                    latestSnapshot.sourceValid = true;
                    latestSnapshot.projectionValid = true;
                    latestSnapshot.rearFacing = projection.rearFacing;
                    latestSnapshot.directionalSampling =
                        projection.directionalSampling;
                    latestSnapshot.lineReferenceValid =
                        projection.lineReferenceValid;
                    latestSnapshot.sharedProjectiveW =
                        projection.sharedProjectiveW;
                    latestSnapshot.sourceWorldPosition = worldPosition;
                    latestSnapshot.stereoCenterOrigin =
                        projection.stereoCenterOrigin;
                    latestSnapshot.sourceWorldDirection =
                        projection.sourceWorldDirection;
                    latestSnapshot.stableLineDirection =
                        projection.stableLineDirection;
                    latestSnapshot.eyeProjectiveW =
                        projection.eyeProjectiveW;
                    latestSnapshot.negativeProjectiveW =
                        projection.negativeProjectiveW;
                    latestSnapshot.frontEyeLocalUv =
                        projection.frontEyeLocalUv;
                    latestSnapshot.publishedSunParams =
                        projection.publishedSunParams;
                    snapshotPublished = true;
                }
            }
            overrides.fetch_add(1, std::memory_order_relaxed);
            if (projection.rearFacing) {
                const auto frames = rearFrameStreak.fetch_add(
                    1,
                    std::memory_order_relaxed) + 1;
                if (snapshotPublished &&
                    frames >= sustainedRearReportFrameCount) {
                    queueSustainedRearProjectionReport();
                }
            } else {
                rearFrameStreak.store(0, std::memory_order_relaxed);
            }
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

            SunbeamsProjectionInput input{
                .worldPosition = worldPosition
            };
            input.rearLineReferenceValid = loadRearLineReference(
                input.rearLineReference);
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
                sky);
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
        result.rearFrameStreak = rearFrameStreak.load(
            std::memory_order_relaxed);
        result.sustainedRearReportQueued =
            sustainedRearReportQueued.load(std::memory_order_acquire);
        result.sustainedRearReportCompleted =
            sustainedRearReportCompleted.load(std::memory_order_acquire);
        result.sustainedRearReportQueueFailures =
            sustainedRearReportQueueFailures.load(
                std::memory_order_relaxed);
        return result;
    }

    bool acquireSunbeamsWorldSource(
        SunbeamsWorldSource& output) noexcept
    {
        output = {};
        std::scoped_lock lock(snapshotMutex);
        if (!latestSnapshot.sourceValid ||
            !latestSnapshot.projectionValid) {
            return false;
        }
        output.valid = true;
        output.direction = latestSnapshot.sourceWorldDirection;
        return true;
    }
}
