#include "PCH.h"

#include "render/DFLightShadowDiagnostic.h"

#include "support/Logger.h"

#include <array>
#include <bit>
#include <cmath>
#include <cstddef>
#include <cstring>
#include <limits>

namespace godrays::render
{
    namespace
    {
        // Independently verified against raw Fallout4VR.exe 1.2.72
        // disassembly and the unpacked executable. BSDFLightShader vtable
        // slot 3 stages the final per-eye directional-shadow constants.
        constexpr std::uintptr_t dFLightVtableRva = 0x030BF3C8;
        constexpr std::size_t techniqueSetupSlot = 3;
        constexpr std::uintptr_t techniqueSetupRva = 0x02922810;
        constexpr std::size_t passDescriptorOffset = 0x48;
        constexpr std::uint32_t directionalDescriptorMask = 0x00000003;
        constexpr std::uint32_t ambientDescriptorMask = 0x00020000;
        constexpr std::uint32_t characterDescriptorMask = 0x04000000;

        // Raw slot-3 disassembly establishes these compiled-program and
        // constant-staging fields. Metadata bytes are float offsets into the
        // staging array; 0xFF means the compiled permutation omitted a value.
        constexpr std::size_t compiledMetadataOffset = 0x78;
        constexpr std::size_t compiledConstantGroupOffset = 0x160;
        constexpr std::size_t constantGroupStagingOffset = 0x10;
        constexpr std::size_t splitBlendMetadataOffset = 0x5F;
        constexpr std::size_t splitDistanceMetadataOffset = 0x60;
        constexpr std::size_t matrixMetadataOffset = 0x61;
        constexpr std::size_t projectionMetadataOffset = 0x63;
        constexpr std::uint8_t omittedConstantLocation = 0xFF;
        constexpr std::size_t matrixFloatCount = dFLightEyeCount *
            dFLightCascadeCount * dFLightMatrixRowCount *
            dFLightMatrixColumnCount;
        constexpr std::size_t auxiliaryFloatCount = 4;
        constexpr std::uint64_t settledCaptureInterval = 512;
        constexpr std::uint64_t rejectedCaptureInterval = 64;
        constexpr std::uint64_t initialCaptureWindow = 256;
        constexpr float nonZeroThreshold = 1.0e-7f;

        constexpr std::array<std::byte, 45> techniqueSetupIdentity{
            std::byte{ 0x48 }, std::byte{ 0x89 }, std::byte{ 0x5C },
            std::byte{ 0x24 }, std::byte{ 0x08 },
            std::byte{ 0x48 }, std::byte{ 0x89 }, std::byte{ 0x54 },
            std::byte{ 0x24 }, std::byte{ 0x10 },
            std::byte{ 0x55 }, std::byte{ 0x56 }, std::byte{ 0x57 },
            std::byte{ 0x41 }, std::byte{ 0x54 },
            std::byte{ 0x41 }, std::byte{ 0x55 },
            std::byte{ 0x41 }, std::byte{ 0x56 },
            std::byte{ 0x41 }, std::byte{ 0x57 },
            std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0xAC },
            std::byte{ 0x24 }, std::byte{ 0xD0 }, std::byte{ 0xFD },
            std::byte{ 0xFF }, std::byte{ 0xFF },
            std::byte{ 0x48 }, std::byte{ 0x81 }, std::byte{ 0xEC },
            std::byte{ 0x30 }, std::byte{ 0x03 }, std::byte{ 0x00 },
            std::byte{ 0x00 },
            std::byte{ 0x44 }, std::byte{ 0x0F }, std::byte{ 0x29 },
            std::byte{ 0xAC }, std::byte{ 0x24 }, std::byte{ 0xB0 },
            std::byte{ 0x02 }, std::byte{ 0x00 }, std::byte{ 0x00 },
        };

        using TechniqueSetupFunction = void(__fastcall*)(
            void* receiver,
            void* pass,
            void* compiledProgram,
            void* techniqueState);

        struct CapturePayload
        {
            std::uint32_t descriptor{};
            std::uint8_t splitBlendLocation{ omittedConstantLocation };
            std::uint8_t splitDistanceLocation{ omittedConstantLocation };
            std::uint8_t matrixLocation{ omittedConstantLocation };
            std::uint8_t projectionLocation{ omittedConstantLocation };
            std::uintptr_t metadata{};
            std::uintptr_t constantGroup{};
            std::uintptr_t staging{};
            std::uint32_t auxiliaryValidMask{};
            std::array<float, auxiliaryFloatCount> splitBlend{};
            std::array<float, auxiliaryFloatCount> splitDistances{};
            std::array<float, auxiliaryFloatCount> projection{};
            std::array<float, matrixFloatCount> matrices{};
            std::uint32_t matrixFiniteMask{};
            std::uint32_t matrixNonZeroMask{};
        };

        struct PointerPatchOutcome
        {
            bool owned{};
            bool protectionRestored{};
            bool rolledBack{};
        };

        std::mutex lifecycleMutex;
        TechniqueSetupFunction originalTechniqueSetup{};
        void** techniqueSetupCell{};
        std::atomic_bool installed{};
        std::atomic_bool identityVerified{};
        std::atomic_bool protectionRestored{};
        std::atomic_uint64_t invocations{};
        std::atomic_uint64_t directionalInvocations{};
        std::atomic_uint64_t successfulCaptures{};
        std::atomic_uint64_t rejectedCaptures{};
        std::atomic_uint64_t contendedCaptures{};
        std::atomic_uint32_t lastDescriptor{};
        std::atomic_bool firstCaptureReportQueued{};
        std::atomic_bool firstCaptureReportCompleted{};
        std::atomic_uint64_t firstCaptureReportQueueFailures{};
        std::atomic_flag captureWriter = ATOMIC_FLAG_INIT;
        std::atomic_uint64_t captureSequence{};
        std::atomic_uint32_t capturedDescriptor{};
        std::atomic_uint32_t capturedLocations{};
        std::atomic_uintptr_t capturedMetadata{};
        std::atomic_uintptr_t capturedConstantGroup{};
        std::atomic_uintptr_t capturedStaging{};
        std::atomic_uint32_t capturedAuxiliaryValidMask{};
        std::array<std::atomic_uint32_t, auxiliaryFloatCount>
            capturedSplitBlend{};
        std::array<std::atomic_uint32_t, auxiliaryFloatCount>
            capturedSplitDistances{};
        std::array<std::atomic_uint32_t, auxiliaryFloatCount>
            capturedProjection{};
        std::array<std::atomic_uint32_t, matrixFloatCount>
            capturedMatrixBits{};
        std::atomic_uint32_t capturedMatrixFiniteMask{};
        std::atomic_uint32_t capturedMatrixNonZeroMask{};

        DWORD WINAPI reportFirstCapture(void*) noexcept
        {
            // This one-shot Windows worker is deliberately outside every
            // renderer callback. It reads only atomically published values;
            // no transient engine pointer is dereferenced. Hook ownership
            // keeps the plugin resident for the process lifetime.
            firstCaptureReportCompleted.store(true, std::memory_order_release);
            logDFLightShadowDiagnosticSnapshot("FirstCaptureWorker");
            return 0;
        }

        void queueFirstCaptureReport() noexcept
        {
            bool expected = false;
            if (!firstCaptureReportQueued.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel,
                    std::memory_order_relaxed)) {
                return;
            }
            if (!QueueUserWorkItem(
                    reportFirstCapture,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                firstCaptureReportQueueFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                firstCaptureReportQueued.store(false, std::memory_order_release);
            }
        }

        [[nodiscard]] bool isReadableRange(
            const void* address,
            std::size_t size) noexcept
        {
            if (!address || size == 0) {
                return false;
            }
            const auto start = reinterpret_cast<std::uintptr_t>(address);
            if (start > std::numeric_limits<std::uintptr_t>::max() - size) {
                return false;
            }
            const auto finish = start + size;
            auto cursor = start;
            while (cursor < finish) {
                MEMORY_BASIC_INFORMATION information{};
                if (VirtualQuery(
                        reinterpret_cast<const void*>(cursor),
                        &information,
                        sizeof(information)) != sizeof(information) ||
                    information.State != MEM_COMMIT ||
                    (information.Protect & (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                    return false;
                }
                const auto regionStart = reinterpret_cast<std::uintptr_t>(
                    information.BaseAddress);
                if (regionStart >
                    std::numeric_limits<std::uintptr_t>::max() -
                        information.RegionSize) {
                    return false;
                }
                const auto regionEnd = regionStart + information.RegionSize;
                if (regionEnd <= cursor) {
                    return false;
                }
                cursor = (std::min)(finish, regionEnd);
            }
            return true;
        }

        [[nodiscard]] bool isExecutableRange(
            const void* address,
            std::size_t size) noexcept
        {
            if (!isReadableRange(address, size)) {
                return false;
            }
            MEMORY_BASIC_INFORMATION information{};
            if (VirtualQuery(address, &information, sizeof(information)) !=
                sizeof(information)) {
                return false;
            }
            constexpr DWORD executableProtection = PAGE_EXECUTE |
                PAGE_EXECUTE_READ | PAGE_EXECUTE_READWRITE |
                PAGE_EXECUTE_WRITECOPY;
            return (information.Protect & executableProtection) != 0;
        }

        [[nodiscard]] bool checkedAddress(
            const void* base,
            std::size_t offset,
            const std::byte*& result) noexcept
        {
            if (!base) {
                return false;
            }
            const auto address = reinterpret_cast<std::uintptr_t>(base);
            if (address >
                std::numeric_limits<std::uintptr_t>::max() - offset) {
                return false;
            }
            result = reinterpret_cast<const std::byte*>(address + offset);
            return true;
        }

        template <class T>
        [[nodiscard]] bool readValue(
            const void* base,
            std::size_t offset,
            T& value) noexcept
        {
            const std::byte* address{};
            if (!checkedAddress(base, offset, address) ||
                !isReadableRange(address, sizeof(value))) {
                return false;
            }
            std::memcpy(&value, address, sizeof(value));
            return true;
        }

        [[nodiscard]] bool readConstantBlock(
            const void* staging,
            std::uint8_t location,
            float* output,
            std::size_t floatCount) noexcept
        {
            if (!staging || !output || floatCount == 0 ||
                location == omittedConstantLocation) {
                return false;
            }
            const auto byteOffset =
                static_cast<std::size_t>(location) * sizeof(float);
            const std::byte* source{};
            if (!checkedAddress(staging, byteOffset, source) ||
                floatCount >
                    std::numeric_limits<std::size_t>::max() / sizeof(float)) {
                return false;
            }
            const auto byteCount = floatCount * sizeof(float);
            if (!isReadableRange(source, byteCount)) {
                return false;
            }
            std::memcpy(output, source, byteCount);
            return true;
        }

        [[nodiscard]] void* readPointerCell(void** cell) noexcept
        {
            return cell ? ReadPointerAcquire(
                              reinterpret_cast<void* const volatile*>(cell)) :
                          nullptr;
        }

        [[nodiscard]] PointerPatchOutcome patchPointerCell(
            void** target,
            void* expected,
            void* replacement) noexcept
        {
            PointerPatchOutcome result;
            if (!target || !expected || !replacement ||
                readPointerCell(target) != expected) {
                return result;
            }
            DWORD oldProtection{};
            if (!VirtualProtect(
                    target,
                    sizeof(*target),
                    PAGE_READWRITE,
                    &oldProtection)) {
                return result;
            }
            auto* observed = InterlockedCompareExchangePointer(
                target,
                replacement,
                expected);
            DWORD discardedProtection{};
            result.protectionRestored = VirtualProtect(
                                            target,
                                            sizeof(*target),
                                            oldProtection,
                                            &discardedProtection) != FALSE;
            FlushInstructionCache(GetCurrentProcess(), target, sizeof(*target));
            result.owned = observed == expected &&
                readPointerCell(target) == replacement;
            if (!result.owned || result.protectionRestored) {
                return result;
            }

            // A hook with altered page protection is not a valid installed
            // state. Roll it back while the page is still writable. If another
            // owner raced us, retain enough state for the loader to stay
            // resident whenever our function pointer remains published.
            observed = InterlockedCompareExchangePointer(
                target,
                expected,
                replacement);
            DWORD secondDiscardedProtection{};
            const auto secondRestore = VirtualProtect(
                target,
                sizeof(*target),
                oldProtection,
                &secondDiscardedProtection);
            FlushInstructionCache(GetCurrentProcess(), target, sizeof(*target));
            result.rolledBack = observed == replacement &&
                readPointerCell(target) == expected;
            result.protectionRestored = secondRestore != FALSE;
            result.owned = readPointerCell(target) == replacement;
            return result;
        }

        [[nodiscard]] bool imageSize(
            const std::byte* image,
            std::size_t& size) noexcept
        {
            if (!isReadableRange(image, sizeof(IMAGE_DOS_HEADER))) {
                return false;
            }
            const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(image);
            if (dos->e_magic != IMAGE_DOS_SIGNATURE || dos->e_lfanew <= 0) {
                return false;
            }
            const std::byte* ntAddress{};
            if (!checkedAddress(
                    image,
                    static_cast<std::size_t>(dos->e_lfanew),
                    ntAddress) ||
                !isReadableRange(ntAddress, sizeof(IMAGE_NT_HEADERS64))) {
                return false;
            }
            const auto* nt =
                reinterpret_cast<const IMAGE_NT_HEADERS64*>(ntAddress);
            if (nt->Signature != IMAGE_NT_SIGNATURE ||
                nt->OptionalHeader.Magic != IMAGE_NT_OPTIONAL_HDR64_MAGIC) {
                return false;
            }
            size = static_cast<std::size_t>(nt->OptionalHeader.SizeOfImage);
            return size != 0;
        }

        [[nodiscard]] bool captureMatrixValidity(
            CapturePayload& payload) noexcept
        {
            for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                for (std::size_t cascade = 0;
                     cascade < dFLightCascadeCount;
                     ++cascade) {
                    const auto matrixIndex = eye * dFLightCascadeCount +
                        cascade;
                    const auto firstFloat = matrixIndex *
                        dFLightMatrixRowCount * dFLightMatrixColumnCount;
                    bool finite = true;
                    bool nonZero = false;
                    for (std::size_t index = 0;
                         index < dFLightMatrixRowCount *
                                 dFLightMatrixColumnCount;
                         ++index) {
                        const auto value = payload.matrices[firstFloat + index];
                        finite = finite && std::isfinite(value);
                        nonZero = nonZero || std::abs(value) > nonZeroThreshold;
                    }
                    const auto bit = static_cast<std::uint32_t>(1u << matrixIndex);
                    if (finite) {
                        payload.matrixFiniteMask |= bit;
                    }
                    if (nonZero) {
                        payload.matrixNonZeroMask |= bit;
                    }
                }
            }
            constexpr std::uint32_t primaryEyeMask =
                (1u << 0) | (1u << dFLightCascadeCount);
            return (payload.matrixFiniteMask & primaryEyeMask) ==
                    primaryEyeMask &&
                (payload.matrixNonZeroMask & primaryEyeMask) == primaryEyeMask;
        }

        [[nodiscard]] bool buildCapture(
            void* pass,
            void* compiledProgram,
            CapturePayload& payload) noexcept
        {
            if (!readValue(
                    pass,
                    passDescriptorOffset,
                    payload.descriptor) ||
                !readValue(
                    compiledProgram,
                    compiledMetadataOffset,
                    payload.metadata) ||
                !readValue(
                    compiledProgram,
                    compiledConstantGroupOffset,
                    payload.constantGroup) ||
                !readValue(
                    reinterpret_cast<const void*>(payload.constantGroup),
                    constantGroupStagingOffset,
                    payload.staging) ||
                !readValue(
                    reinterpret_cast<const void*>(payload.metadata),
                    splitBlendMetadataOffset,
                    payload.splitBlendLocation) ||
                !readValue(
                    reinterpret_cast<const void*>(payload.metadata),
                    splitDistanceMetadataOffset,
                    payload.splitDistanceLocation) ||
                !readValue(
                    reinterpret_cast<const void*>(payload.metadata),
                    matrixMetadataOffset,
                    payload.matrixLocation) ||
                !readValue(
                    reinterpret_cast<const void*>(payload.metadata),
                    projectionMetadataOffset,
                    payload.projectionLocation) ||
                !readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.matrixLocation,
                    payload.matrices.data(),
                    payload.matrices.size())) {
                return false;
            }

            if (readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.splitBlendLocation,
                    payload.splitBlend.data(),
                    payload.splitBlend.size())) {
                payload.auxiliaryValidMask |= 1u << 0;
            }
            if (readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.splitDistanceLocation,
                    payload.splitDistances.data(),
                    payload.splitDistances.size())) {
                payload.auxiliaryValidMask |= 1u << 1;
            }
            if (readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.projectionLocation,
                    payload.projection.data(),
                    payload.projection.size())) {
                payload.auxiliaryValidMask |= 1u << 2;
            }
            return captureMatrixValidity(payload);
        }

        void publishCapture(const CapturePayload& payload) noexcept
        {
            if (captureWriter.test_and_set(std::memory_order_acquire)) {
                contendedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            captureSequence.fetch_add(1, std::memory_order_acq_rel);
            capturedDescriptor.store(payload.descriptor, std::memory_order_relaxed);
            const auto locations = static_cast<std::uint32_t>(
                payload.splitBlendLocation) |
                (static_cast<std::uint32_t>(payload.splitDistanceLocation) << 8) |
                (static_cast<std::uint32_t>(payload.matrixLocation) << 16) |
                (static_cast<std::uint32_t>(payload.projectionLocation) << 24);
            capturedLocations.store(locations, std::memory_order_relaxed);
            capturedMetadata.store(payload.metadata, std::memory_order_relaxed);
            capturedConstantGroup.store(
                payload.constantGroup,
                std::memory_order_relaxed);
            capturedStaging.store(payload.staging, std::memory_order_relaxed);
            capturedAuxiliaryValidMask.store(
                payload.auxiliaryValidMask,
                std::memory_order_relaxed);
            for (std::size_t index = 0; index < auxiliaryFloatCount; ++index) {
                capturedSplitBlend[index].store(
                    std::bit_cast<std::uint32_t>(payload.splitBlend[index]),
                    std::memory_order_relaxed);
                capturedSplitDistances[index].store(
                    std::bit_cast<std::uint32_t>(payload.splitDistances[index]),
                    std::memory_order_relaxed);
                capturedProjection[index].store(
                    std::bit_cast<std::uint32_t>(payload.projection[index]),
                    std::memory_order_relaxed);
            }
            for (std::size_t index = 0; index < matrixFloatCount; ++index) {
                capturedMatrixBits[index].store(
                    std::bit_cast<std::uint32_t>(payload.matrices[index]),
                    std::memory_order_relaxed);
            }
            capturedMatrixFiniteMask.store(
                payload.matrixFiniteMask,
                std::memory_order_relaxed);
            capturedMatrixNonZeroMask.store(
                payload.matrixNonZeroMask,
                std::memory_order_relaxed);
            captureSequence.fetch_add(1, std::memory_order_release);
            successfulCaptures.fetch_add(1, std::memory_order_release);
            captureWriter.clear(std::memory_order_release);
            queueFirstCaptureReport();
        }

        void captureDirectionalConstants(
            void* pass,
            void* compiledProgram) noexcept
        {
            std::uint32_t descriptor{};
            if (!readValue(pass, passDescriptorOffset, descriptor)) {
                rejectedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            lastDescriptor.store(descriptor, std::memory_order_relaxed);
            if ((descriptor & directionalDescriptorMask) == 0 ||
                (descriptor & ambientDescriptorMask) != 0 ||
                (descriptor & characterDescriptorMask) != 0) {
                return;
            }
            const auto directional = directionalInvocations.fetch_add(
                                         1,
                                         std::memory_order_relaxed) +
                1;
            const auto captures =
                successfulCaptures.load(std::memory_order_relaxed);
            const auto shouldCapture = captures != 0 ?
                directional % settledCaptureInterval == 0 :
                directional <= initialCaptureWindow ||
                    directional % rejectedCaptureInterval == 0;
            if (!shouldCapture) {
                return;
            }

            CapturePayload payload;
            if (!buildCapture(pass, compiledProgram, payload)) {
                rejectedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            publishCapture(payload);
        }

        void __fastcall hookTechniqueSetup(
            void* receiver,
            void* pass,
            void* compiledProgram,
            void* techniqueState) noexcept
        {
            originalTechniqueSetup(
                receiver,
                pass,
                compiledProgram,
                techniqueState);
            invocations.fetch_add(1, std::memory_order_relaxed);
            captureDirectionalConstants(pass, compiledProgram);
        }

        void readPublishedCapture(
            DFLightShadowDiagnosticSnapshot& output) noexcept
        {
            for (std::size_t attempt = 0; attempt < 4; ++attempt) {
                const auto before =
                    captureSequence.load(std::memory_order_acquire);
                if ((before & 1u) != 0) {
                    continue;
                }
                output.lastDescriptor =
                    capturedDescriptor.load(std::memory_order_relaxed);
                const auto locations =
                    capturedLocations.load(std::memory_order_relaxed);
                output.splitBlendLocation =
                    static_cast<std::uint8_t>(locations & 0xFFu);
                output.splitDistanceLocation =
                    static_cast<std::uint8_t>((locations >> 8) & 0xFFu);
                output.matrixLocation =
                    static_cast<std::uint8_t>((locations >> 16) & 0xFFu);
                output.projectionLocation =
                    static_cast<std::uint8_t>((locations >> 24) & 0xFFu);
                output.metadata =
                    capturedMetadata.load(std::memory_order_relaxed);
                output.constantGroup =
                    capturedConstantGroup.load(std::memory_order_relaxed);
                output.staging =
                    capturedStaging.load(std::memory_order_relaxed);
                const auto validMask =
                    capturedAuxiliaryValidMask.load(std::memory_order_relaxed);
                output.splitBlendValid = (validMask & (1u << 0)) != 0;
                output.splitDistancesValid = (validMask & (1u << 1)) != 0;
                output.projectionValid = (validMask & (1u << 2)) != 0;
                for (std::size_t index = 0;
                     index < auxiliaryFloatCount;
                     ++index) {
                    output.splitBlend[index] = std::bit_cast<float>(
                        capturedSplitBlend[index].load(
                            std::memory_order_relaxed));
                    output.splitDistances[index] = std::bit_cast<float>(
                        capturedSplitDistances[index].load(
                            std::memory_order_relaxed));
                    output.projection[index] = std::bit_cast<float>(
                        capturedProjection[index].load(
                            std::memory_order_relaxed));
                }
                for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                    for (std::size_t cascade = 0;
                         cascade < dFLightCascadeCount;
                         ++cascade) {
                        const auto matrixIndex =
                            eye * dFLightCascadeCount + cascade;
                        for (std::size_t row = 0;
                             row < dFLightMatrixRowCount;
                             ++row) {
                            for (std::size_t column = 0;
                                 column < dFLightMatrixColumnCount;
                                 ++column) {
                                const auto flatIndex =
                                    ((matrixIndex * dFLightMatrixRowCount + row) *
                                         dFLightMatrixColumnCount) +
                                    column;
                                output.matrices[eye][cascade][row][column] =
                                    std::bit_cast<float>(
                                        capturedMatrixBits[flatIndex].load(
                                            std::memory_order_relaxed));
                            }
                        }
                    }
                }
                const auto finiteMask =
                    capturedMatrixFiniteMask.load(std::memory_order_relaxed);
                const auto nonZeroMask =
                    capturedMatrixNonZeroMask.load(std::memory_order_relaxed);
                for (std::size_t index = 0;
                     index < output.matrixFinite.size();
                     ++index) {
                    output.matrixFinite[index] =
                        (finiteMask & (1u << index)) != 0;
                    output.matrixNonZero[index] =
                        (nonZeroMask & (1u << index)) != 0;
                }
                const auto after =
                    captureSequence.load(std::memory_order_acquire);
                if (before == after && (after & 1u) == 0) {
                    output.captureStable = true;
                    return;
                }
            }
        }
    }

    bool installDFLightShadowDiagnostic() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        if (installed.load(std::memory_order_acquire)) {
            return ownsDFLightShadowDiagnosticHook() &&
                protectionRestored.load(std::memory_order_acquire);
        }
        if (!REL::Module::IsVR() ||
            REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72) {
            return false;
        }

        const auto moduleBase = REL::Module::get().base();
        auto* image = reinterpret_cast<std::byte*>(moduleBase);
        std::size_t executableImageSize{};
        if (!imageSize(image, executableImageSize) ||
            dFLightVtableRva +
                    (techniqueSetupSlot + 1) * sizeof(void*) >
                executableImageSize ||
            techniqueSetupRva + techniqueSetupIdentity.size() >
                executableImageSize) {
            logging::critical(
                "DFLight shadow diagnostic rejected invalid Fallout4VR image bounds.");
            return false;
        }

        auto** cell = reinterpret_cast<void**>(
            image + dFLightVtableRva + techniqueSetupSlot * sizeof(void*));
        auto* expected = image + techniqueSetupRva;
        if (!isReadableRange(cell, sizeof(*cell)) ||
            readPointerCell(cell) != expected ||
            !isExecutableRange(expected, techniqueSetupIdentity.size()) ||
            std::memcmp(
                expected,
                techniqueSetupIdentity.data(),
                techniqueSetupIdentity.size()) != 0) {
            logging::critical(
                "DFLight shadow diagnostic live vtable/function identity gate failed.");
            return false;
        }
        identityVerified.store(true, std::memory_order_release);
        originalTechniqueSetup =
            reinterpret_cast<TechniqueSetupFunction>(expected);
        techniqueSetupCell = cell;

        const auto outcome = patchPointerCell(
            cell,
            expected,
            reinterpret_cast<void*>(&hookTechniqueSetup));
        protectionRestored.store(
            outcome.protectionRestored,
            std::memory_order_release);
        installed.store(outcome.owned, std::memory_order_release);
        if (!outcome.owned || !outcome.protectionRestored) {
            if (!outcome.owned) {
                originalTechniqueSetup = nullptr;
                techniqueSetupCell = nullptr;
            }
            logging::critical(
                "DFLight shadow diagnostic vtable patch failed (owned={}, protectionRestored={}, rolledBack={}).",
                outcome.owned,
                outcome.protectionRestored,
                outcome.rolledBack);
            return false;
        }

        logging::info(
            "Installed verified Fallout4VR DFLight slot-3 shadow-constant diagnostic (vtable RVA 0x030BF3C8, target RVA 0x02922810)." );
        return true;
    }

    bool ownsDFLightShadowDiagnosticHook() noexcept
    {
        return installed.load(std::memory_order_acquire) &&
            readPointerCell(techniqueSetupCell) ==
                reinterpret_cast<void*>(&hookTechniqueSetup);
    }

    DFLightShadowDiagnosticSnapshot
        dFLightShadowDiagnosticSnapshot() noexcept
    {
        DFLightShadowDiagnosticSnapshot result;
        result.installed = installed.load(std::memory_order_acquire);
        result.vtableOwned = ownsDFLightShadowDiagnosticHook();
        result.identityVerified =
            identityVerified.load(std::memory_order_acquire);
        result.protectionRestored =
            protectionRestored.load(std::memory_order_acquire);
        result.invocations = invocations.load(std::memory_order_relaxed);
        result.directionalInvocations =
            directionalInvocations.load(std::memory_order_relaxed);
        result.rejectedCaptures =
            rejectedCaptures.load(std::memory_order_relaxed);
        result.contendedCaptures =
            contendedCaptures.load(std::memory_order_relaxed);
        result.firstCaptureReportQueued =
            firstCaptureReportQueued.load(std::memory_order_acquire);
        result.firstCaptureReportCompleted =
            firstCaptureReportCompleted.load(std::memory_order_acquire);
        result.firstCaptureReportQueueFailures =
            firstCaptureReportQueueFailures.load(std::memory_order_relaxed);
        readPublishedCapture(result);
        result.successfulCaptures =
            successfulCaptures.load(std::memory_order_acquire);
        if (result.successfulCaptures == 0) {
            result.lastDescriptor =
                lastDescriptor.load(std::memory_order_relaxed);
        }
        return result;
    }

    void logDFLightShadowDiagnosticSnapshot(const char* trigger) noexcept
    {
        const auto snapshot = dFLightShadowDiagnosticSnapshot();
        logging::info(
            "DFLight shadow snapshot [{}]: installed={}, owned={}, identity={}, protectionRestored={}, stable={}, invocations={}, directional={}, captures={}, rejected={}, contended={}, reportQueued={}, reportCompleted={}, reportQueueFailures={}, descriptor=0x{:08X}, metadata=0x{:X}, constantGroup=0x{:X}, staging=0x{:X}, locations=[splitBlend={},splitDistances={},matrices={},projection={}], valid=[{},{},{}], splitBlend=[{},{},{},{}], splitDistances=[{},{},{},{}], projection=[{},{},{},{}].",
            trigger ? trigger : "unknown",
            snapshot.installed,
            snapshot.vtableOwned,
            snapshot.identityVerified,
            snapshot.protectionRestored,
            snapshot.captureStable,
            snapshot.invocations,
            snapshot.directionalInvocations,
            snapshot.successfulCaptures,
            snapshot.rejectedCaptures,
            snapshot.contendedCaptures,
            snapshot.firstCaptureReportQueued,
            snapshot.firstCaptureReportCompleted,
            snapshot.firstCaptureReportQueueFailures,
            snapshot.lastDescriptor,
            snapshot.metadata,
            snapshot.constantGroup,
            snapshot.staging,
            static_cast<std::uint32_t>(snapshot.splitBlendLocation),
            static_cast<std::uint32_t>(snapshot.splitDistanceLocation),
            static_cast<std::uint32_t>(snapshot.matrixLocation),
            static_cast<std::uint32_t>(snapshot.projectionLocation),
            snapshot.splitBlendValid,
            snapshot.splitDistancesValid,
            snapshot.projectionValid,
            snapshot.splitBlend[0],
            snapshot.splitBlend[1],
            snapshot.splitBlend[2],
            snapshot.splitBlend[3],
            snapshot.splitDistances[0],
            snapshot.splitDistances[1],
            snapshot.splitDistances[2],
            snapshot.splitDistances[3],
            snapshot.projection[0],
            snapshot.projection[1],
            snapshot.projection[2],
            snapshot.projection[3]);
        if (!snapshot.captureStable || snapshot.successfulCaptures == 0) {
            return;
        }
        for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
            for (std::size_t cascade = 0;
                 cascade < dFLightCascadeCount;
                 ++cascade) {
                const auto& rows = snapshot.matrices[eye][cascade];
                const auto validity = eye * dFLightCascadeCount + cascade;
                logging::info(
                    "DFLight shadow matrix eye {} cascade {}: finite={}, nonZero={}, rows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]].",
                    eye,
                    cascade,
                    snapshot.matrixFinite[validity],
                    snapshot.matrixNonZero[validity],
                    rows[0][0],
                    rows[0][1],
                    rows[0][2],
                    rows[0][3],
                    rows[1][0],
                    rows[1][1],
                    rows[1][2],
                    rows[1][3],
                    rows[2][0],
                    rows[2][1],
                    rows[2][2],
                    rows[2][3]);
            }
        }
    }
}
