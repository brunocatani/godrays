#include "PCH.h"

#include "render/SunbeamsWorldFix.h"

#include "render/StereoCamera.h"
#include "render/SunbeamsProjectionModel.h"
#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <array>
#include <bit>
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
        // ImageSpaceEffectSunbeams::UpdateParams writes its otherwise-unused
        // CameraParams float4 through this exact E8 before writing SunParams.
        // FO4VR 1.2.72.0: E8 E0 53 F8 FF -> 0x1428122B0.
        constexpr std::uintptr_t sunbeamsCameraParamsCallsiteRva =
            0x0288CECB;
        constexpr std::uintptr_t constantVectorWriterRva = 0x028122B0;
        constexpr std::uintptr_t skyRootPointerRva = 0x05B042C0;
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
        using ConstantVectorWriter = void (*)(
            void* parameterBuffer,
            std::uint32_t vectorIndex,
            float x,
            float y,
            float z,
            float w);

        static_assert(std::atomic<std::uint32_t>::is_always_lock_free);
        static_assert(std::atomic<std::uint64_t>::is_always_lock_free);

        std::mutex lifecycleMutex;
        std::mutex snapshotMutex;
        std::atomic<bool> installed{};
        std::atomic<std::uint64_t> invocations{};
        std::atomic<std::uint64_t> overrides{};
        std::atomic<std::uint64_t> rejectedSources{};
        std::atomic<std::uint64_t> rejectedProjections{};
        std::atomic<std::uint64_t> cameraParamsInvocations{};
        std::atomic<std::uint64_t> stereoCoordinateUploads{};
        std::atomic<std::uint64_t> monoCoordinateFallbacks{};
        std::atomic<std::uint64_t> eyeCoordinateSequence{};
        std::atomic<bool> eyeCoordinatesValid{};
        std::array<std::atomic<std::uint32_t>, 4> eyeCoordinateBits{};
        std::uintptr_t moduleBase{};
        std::uintptr_t writerTailBranch{};
        std::uintptr_t writerTarget{};
        std::uintptr_t cameraParamsCallsite{};
        std::uintptr_t constantVectorWriterTarget{};
        SunbeamsWriter originalWriter{};
        ConstantVectorWriter originalConstantVectorWriter{};
        runtime::ExecutableBranchPatch branchPatch;
        runtime::ExecutableCallPatch cameraParamsCallPatch;
        std::array<float, 2> lastStableDirection{ 1.0f, 0.0f };
        SunbeamsWorldFixSnapshot latestSnapshot{};

        void invalidateEyeCoordinates() noexcept
        {
            eyeCoordinateSequence.fetch_add(1, std::memory_order_acq_rel);
            eyeCoordinatesValid.store(false, std::memory_order_relaxed);
            eyeCoordinateSequence.fetch_add(1, std::memory_order_release);
        }

        void publishEyeCoordinates(
            const std::array<std::array<float, 2>, 2>& coordinates) noexcept
        {
            eyeCoordinateSequence.fetch_add(1, std::memory_order_acq_rel);
            for (std::size_t eye = 0; eye < coordinates.size(); ++eye) {
                for (std::size_t component = 0;
                     component < coordinates[eye].size();
                     ++component) {
                    eyeCoordinateBits[eye * 2 + component].store(
                        std::bit_cast<std::uint32_t>(
                            coordinates[eye][component]),
                        std::memory_order_relaxed);
                }
            }
            eyeCoordinatesValid.store(true, std::memory_order_relaxed);
            eyeCoordinateSequence.fetch_add(1, std::memory_order_release);
        }

        [[nodiscard]] bool readEyeCoordinates(
            std::array<float, 4>& coordinates) noexcept
        {
            constexpr std::uint32_t maximumAttempts = 4;
            for (std::uint32_t attempt = 0;
                 attempt < maximumAttempts;
                 ++attempt) {
                const auto sequenceBefore = eyeCoordinateSequence.load(
                    std::memory_order_acquire);
                if ((sequenceBefore & 1) != 0) {
                    continue;
                }
                const auto valid = eyeCoordinatesValid.load(
                    std::memory_order_relaxed);
                std::array<std::uint32_t, 4> bits{};
                for (std::size_t index = 0; index < bits.size(); ++index) {
                    bits[index] = eyeCoordinateBits[index].load(
                        std::memory_order_relaxed);
                }
                const auto sequenceAfter = eyeCoordinateSequence.load(
                    std::memory_order_acquire);
                if (sequenceBefore != sequenceAfter ||
                    (sequenceAfter & 1) != 0) {
                    continue;
                }
                if (!valid) {
                    return false;
                }
                for (std::size_t index = 0;
                     index < coordinates.size();
                     ++index) {
                    coordinates[index] = std::bit_cast<float>(bits[index]);
                }
                return sunbeams_projection_model::finiteValues(
                    coordinates.data(),
                    coordinates.size());
            }
            return false;
        }

        [[nodiscard]] std::array<float, 4>
            monoSunCoordinates() noexcept
        {
            const auto* const position = reinterpret_cast<const float*>(
                moduleBase + sunbeamsPositionRva);
            if (position && sunbeams_projection_model::finiteValues(
                    position,
                    2)) {
                return {
                    position[0],
                    position[1],
                    position[0],
                    position[1]
                };
            }
            return { 0.5f, 0.5f, 0.5f, 0.5f };
        }

        void hookSunbeamsCameraParams(
            void* parameterBuffer,
            const std::uint32_t vectorIndex,
            const float x,
            const float y,
            const float z,
            const float w) noexcept
        {
            const auto writer = originalConstantVectorWriter;
            if (!writer) {
                return;
            }
            cameraParamsInvocations.fetch_add(1, std::memory_order_relaxed);
            if (vectorIndex != 1) {
                writer(parameterBuffer, vectorIndex, x, y, z, w);
                return;
            }

            std::array<float, 4> coordinates{};
            if (readEyeCoordinates(coordinates)) {
                stereoCoordinateUploads.fetch_add(
                    1,
                    std::memory_order_relaxed);
            } else {
                coordinates = monoSunCoordinates();
                monoCoordinateFallbacks.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            writer(
                parameterBuffer,
                vectorIndex,
                coordinates[0],
                coordinates[1],
                coordinates[2],
                coordinates[3]);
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
            publishEyeCoordinates(projection.eyeLocalUv);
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
            lastStableDirection = projection.stableDirection;

            std::unique_lock snapshotLock(
                snapshotMutex,
                std::try_to_lock);
            if (snapshotLock.owns_lock()) {
                latestSnapshot.sourceValid = true;
                latestSnapshot.projectionValid = true;
                latestSnapshot.behindCamera = projection.behindCamera;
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
            invalidateEyeCoordinates();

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
                .worldPosition = worldPosition,
                .behindCameraFallbackDirection = lastStableDirection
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
            publishCorrection(projection, worldPosition, sky);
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
        cameraParamsCallsite =
            moduleBase + sunbeamsCameraParamsCallsiteRva;
        constantVectorWriterTarget =
            moduleBase + constantVectorWriterRva;
        std::array<std::uint8_t, 5> originalBranch{};
        std::array<std::uint8_t, 5> originalCameraParamsCall{};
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
        const auto cameraParamsCallReadable = moduleBase != 0 &&
            runtime::readProcessBytes(
                cameraParamsCallsite,
                originalCameraParamsCall);
        const auto cameraParamsCallMatches = cameraParamsCallReadable &&
            runtime::callTargets(
                cameraParamsCallsite,
                constantVectorWriterTarget);
        if (!moduleBase || !writerMatches || !branchMatches ||
            !cameraParamsCallMatches) {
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
            logging::critical(
                "FO4VR retained Sunbeams CameraParams call identity rejected: readable={}, directE8={}, match={}, address=0x{:X}, observed=[{:02X} {:02X} {:02X} {:02X} {:02X}], expectedTarget=0x{:X}; no unknown hook was chained or overwritten.",
                cameraParamsCallReadable,
                cameraParamsCallReadable &&
                    originalCameraParamsCall[0] == 0xE8,
                cameraParamsCallMatches,
                cameraParamsCallsite,
                originalCameraParamsCall[0],
                originalCameraParamsCall[1],
                originalCameraParamsCall[2],
                originalCameraParamsCall[3],
                originalCameraParamsCall[4],
                constantVectorWriterTarget);
            return false;
        }

        originalWriter = reinterpret_cast<SunbeamsWriter>(writerTarget);
        originalConstantVectorWriter =
            reinterpret_cast<ConstantVectorWriter>(
                constantVectorWriterTarget);
        branchPatch.configure(writerTailBranch, originalBranch);
        cameraParamsCallPatch.configure(
            cameraParamsCallsite,
            originalCameraParamsCall);
        try {
            auto& trampoline = F4SE::GetTrampoline();
            cameraParamsCallPatch.markPotentiallyInstalled();
            const auto observedCameraParamsTarget =
                trampoline.write_call<5>(
                    cameraParamsCallsite,
                    hookSunbeamsCameraParams);
            if (observedCameraParamsTarget !=
                    constantVectorWriterTarget ||
                !cameraParamsCallPatch.captureInstalledBytes()) {
                const auto cameraRestored =
                    cameraParamsCallPatch.rollback();
                logging::critical(
                    "FO4VR retained Sunbeams CameraParams hook returned an unexpected target; rollback={}",
                    cameraRestored);
                return false;
            }
            branchPatch.markPotentiallyInstalled();
            const auto observedTarget = trampoline.write_branch<5>(
                writerTailBranch,
                hookSunbeamsWriter);
            if (observedTarget != writerTarget ||
                !branchPatch.captureInstalledBytes()) {
                const auto branchRestored = branchPatch.rollback();
                const auto cameraRestored =
                    cameraParamsCallPatch.rollback();
                logging::critical(
                    "FO4VR retained Sunbeams tail-branch hook returned an unexpected target; rollback=[branch={},cameraParams={}].",
                    branchRestored,
                    cameraRestored);
                return false;
            }
        } catch (const std::exception& error) {
            const auto branchRestored = branchPatch.rollback();
            const auto cameraRestored = cameraParamsCallPatch.rollback();
            logging::critical(
                "FO4VR retained Sunbeams hook installation failed (rollback=[branch={},cameraParams={}]): {}",
                branchRestored,
                cameraRestored,
                error.what());
            return false;
        } catch (...) {
            const auto branchRestored = branchPatch.rollback();
            const auto cameraRestored = cameraParamsCallPatch.rollback();
            logging::critical(
                "FO4VR retained Sunbeams hook installation failed with an unknown exception (rollback=[branch={},cameraParams={}]).",
                branchRestored,
                cameraRestored);
            return false;
        }

        {
            std::scoped_lock snapshotLock(snapshotMutex);
            latestSnapshot.installed = true;
        }
        installed.store(true, std::memory_order_release);
        logging::info(
            "Installed guarded FO4VR retained Sunbeams stereo world-projection hooks: tailBranch=0x{:X}, writer=0x{:X}, cameraParamsCall=0x{:X}, constantWriter=0x{:X}.",
            writerTailBranch,
            writerTarget,
            cameraParamsCallsite,
            constantVectorWriterTarget);
        return true;
    }

    bool ownsSunbeamsWorldFixHook() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        return branchPatch.ownsCode() &&
            cameraParamsCallPatch.ownsCode();
    }

    SunbeamsWorldFixSnapshot sunbeamsWorldFixSnapshot() noexcept
    {
        std::scoped_lock lock(lifecycleMutex, snapshotMutex);
        auto result = latestSnapshot;
        result.installed = installed.load(std::memory_order_acquire);
        result.branchOwned = branchPatch.ownsCode();
        result.cameraParamsCallOwned = cameraParamsCallPatch.ownsCode();
        result.invocations = invocations.load(std::memory_order_relaxed);
        result.overrides = overrides.load(std::memory_order_relaxed);
        result.rejectedSources = rejectedSources.load(
            std::memory_order_relaxed);
        result.rejectedProjections = rejectedProjections.load(
            std::memory_order_relaxed);
        result.cameraParamsInvocations = cameraParamsInvocations.load(
            std::memory_order_relaxed);
        result.stereoCoordinateUploads = stereoCoordinateUploads.load(
            std::memory_order_relaxed);
        result.monoCoordinateFallbacks = monoCoordinateFallbacks.load(
            std::memory_order_relaxed);
        return result;
    }
}
