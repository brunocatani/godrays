#include "PCH.h"

#include "render/DFLightShadowDiagnostic.h"
#include "render/ShadowResourceDiagnostic.h"

#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <wrl/client.h>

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
        // disassembly and the unpacked executable. The two FO4VR-only
        // BSDFLightShader vtable entries at slots 2/3 build the pass packet
        // and stage the final per-eye directional-shadow constants. Flat FO4
        // lacks both entries. Slot 2's exact call at 0x1429225F4 inserts the
        // selected resource into the packet's pixel-stage t5 entry.
        constexpr std::uintptr_t dFLightVtableRva = 0x030BF3C8;
        constexpr std::size_t packetSetupSlot = 2;
        constexpr std::uintptr_t packetSetupRva = 0x029223E0;
        constexpr std::size_t techniqueSetupSlot = 3;
        constexpr std::uintptr_t techniqueSetupRva = 0x02922810;
        constexpr std::size_t passDescriptorOffset = 0x48;
        constexpr std::uint32_t directionalDescriptorMask = 0x00000003;
        constexpr std::uint32_t ambientDescriptorMask = 0x00020000;
        constexpr std::uint32_t characterDescriptorMask = 0x04000000;

        // Raw slot-2 path 0x142922582..0x1429225F8 reads the same selected
        // 0x110-byte cascade entry and stages its +0x60 resource ID in packet
        // slots 4 and 5. Packet helper 0x14292FBC0 remaps through fixed object
        // 0x1438AC010, obtains the 0x98-byte registry entry, stores that entry
        // at packet + 0xAA8 + slot*8 for stage argument zero, and marks the
        // packet bit. The caller forwards the packet-bearing descriptor at
        // 0x1429227C5; the downstream submission semantics remain unknown.
        constexpr std::uintptr_t activeShadowPacketPathRva = 0x02922582;
        constexpr std::uintptr_t pixelShadowPacketCallsiteRva = 0x029225F4;
        constexpr std::uintptr_t packetForwardBoundaryRva = 0x029227B1;
        constexpr std::uintptr_t packetResourceStageLayoutRva = 0x0292FBD5;
        constexpr std::uintptr_t packetResourceStageResolutionRva =
            0x0292FC3A;
        constexpr std::uintptr_t packetResourceStageRva = 0x0292FBC0;
        constexpr std::uintptr_t resourceIdRemapRva = 0x01DBB4F0;
        constexpr std::uintptr_t resourceBindingObjectRva = 0x038AC010;
        constexpr std::size_t resourceIdRemapOffset = 0x15FC;
        constexpr std::uintptr_t resourceTableRva = 0x0623B960;
        constexpr std::size_t resourceTableStride = 0x98;
        constexpr std::size_t packetPixelResourceEntryBaseOffset = 0xAA8;
        constexpr std::size_t pixelShaderShadowSlot = 5;
        constexpr std::uint32_t expectedShadowWidth = 8192;
        constexpr std::uint32_t expectedShadowHeight = 8192;
        constexpr std::uint32_t expectedShadowArraySize = 4;
        constexpr std::array<std::uint8_t, 5> originalPixelShadowPacketCall{
            0xE8, 0xC7, 0xD5, 0x00, 0x00
        };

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
        constexpr std::uint64_t maximumBindingCaptureAttempts = 16;
        constexpr std::size_t maximumQualifiedShadowResources = 8;
        constexpr std::size_t invalidQualifiedShadowResourceIndex =
            maximumQualifiedShadowResources;
        constexpr float nonZeroThreshold = 1.0e-7f;

        constexpr std::array<std::byte, 45> packetSetupIdentity{
            std::byte{ 0x48 }, std::byte{ 0x89 }, std::byte{ 0x5C },
            std::byte{ 0x24 }, std::byte{ 0x10 }, std::byte{ 0x4C },
            std::byte{ 0x89 }, std::byte{ 0x44 }, std::byte{ 0x24 },
            std::byte{ 0x18 }, std::byte{ 0x55 }, std::byte{ 0x56 },
            std::byte{ 0x57 }, std::byte{ 0x41 }, std::byte{ 0x54 },
            std::byte{ 0x41 }, std::byte{ 0x55 }, std::byte{ 0x41 },
            std::byte{ 0x56 }, std::byte{ 0x41 }, std::byte{ 0x57 },
            std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0xAC },
            std::byte{ 0x24 }, std::byte{ 0xE0 }, std::byte{ 0xE6 },
            std::byte{ 0xFF }, std::byte{ 0xFF }, std::byte{ 0xB8 },
            std::byte{ 0x20 }, std::byte{ 0x1A }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0xE8 }, std::byte{ 0x69 },
            std::byte{ 0xF2 }, std::byte{ 0x06 }, std::byte{ 0x00 },
            std::byte{ 0x48 }, std::byte{ 0x2B }, std::byte{ 0xE0 },
            std::byte{ 0x4C }, std::byte{ 0x8B }, std::byte{ 0x6A },
        };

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

        constexpr std::array<std::byte, 119> activeShadowPacketPathIdentity{
            std::byte{ 0x41 }, std::byte{ 0xF7 }, std::byte{ 0xC6 }, std::byte{ 0x03 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x02 }, std::byte{ 0x74 },
            std::byte{ 0x73 }, std::byte{ 0x41 }, std::byte{ 0xF7 }, std::byte{ 0xC6 }, std::byte{ 0x40 }, std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x0F }, std::byte{ 0x85 }, std::byte{ 0x38 }, std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x41 }, std::byte{ 0xF6 },
            std::byte{ 0xC6 }, std::byte{ 0x02 }, std::byte{ 0x0F }, std::byte{ 0x84 }, std::byte{ 0x2E }, std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0x43 }, std::byte{ 0x38 }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0x4B }, std::byte{ 0x4D },
            std::byte{ 0x41 }, std::byte{ 0x8D }, std::byte{ 0x55 }, std::byte{ 0x03 }, std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0x00 }, std::byte{ 0x48 },
            std::byte{ 0x69 }, std::byte{ 0xC9 }, std::byte{ 0x10 }, std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x45 }, std::byte{ 0x33 },
            std::byte{ 0xC9 }, std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0x80 }, std::byte{ 0x98 }, std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x89 }, std::byte{ 0x74 }, std::byte{ 0x24 }, std::byte{ 0x28 }, std::byte{ 0x89 }, std::byte{ 0x74 }, std::byte{ 0x24 }, std::byte{ 0x20 },
            std::byte{ 0x8B }, std::byte{ 0x5C }, std::byte{ 0x08 }, std::byte{ 0x60 }, std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x4D }, std::byte{ 0xC0 },
            std::byte{ 0x44 }, std::byte{ 0x8B }, std::byte{ 0xC3 }, std::byte{ 0xE8 }, std::byte{ 0xE6 }, std::byte{ 0xD5 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x41 }, std::byte{ 0x8D }, std::byte{ 0x55 }, std::byte{ 0x04 }, std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x4D }, std::byte{ 0xC0 },
            std::byte{ 0x45 }, std::byte{ 0x33 }, std::byte{ 0xC9 }, std::byte{ 0x44 }, std::byte{ 0x8B }, std::byte{ 0xC3 }, std::byte{ 0x89 }, std::byte{ 0x74 },
            std::byte{ 0x24 }, std::byte{ 0x28 }, std::byte{ 0xC7 }, std::byte{ 0x44 }, std::byte{ 0x24 }, std::byte{ 0x20 }, std::byte{ 0x04 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0xE8 }, std::byte{ 0xC7 }, std::byte{ 0xD5 }, std::byte{ 0x00 }, std::byte{ 0x00 },
        };

        constexpr std::array<std::byte, 25> packetForwardBoundaryIdentity{
            std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x0D },
            std::byte{ 0x58 }, std::byte{ 0x98 }, std::byte{ 0xF8 },
            std::byte{ 0x00 }, std::byte{ 0xE8 }, std::byte{ 0xC3 },
            std::byte{ 0x77 }, std::byte{ 0x49 }, std::byte{ 0xFF },
            std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x54 },
            std::byte{ 0x24 }, std::byte{ 0x40 }, std::byte{ 0x48 },
            std::byte{ 0x8B }, std::byte{ 0xCF }, std::byte{ 0xE8 },
            std::byte{ 0x36 }, std::byte{ 0x12 }, std::byte{ 0xEF },
            std::byte{ 0xFF },
        };

        constexpr std::array<std::byte, 31> packetResourceStageLayoutIdentity{
            std::byte{ 0x48 }, std::byte{ 0x63 }, std::byte{ 0x7C }, std::byte{ 0x24 }, std::byte{ 0x58 }, std::byte{ 0x8B }, std::byte{ 0xF2 }, std::byte{ 0x48 },
            std::byte{ 0x8B }, std::byte{ 0xD9 }, std::byte{ 0x4C }, std::byte{ 0x8B }, std::byte{ 0xD7 }, std::byte{ 0x49 }, std::byte{ 0xC1 }, std::byte{ 0xE2 },
            std::byte{ 0x04 }, std::byte{ 0x4C }, std::byte{ 0x03 }, std::byte{ 0xD6 }, std::byte{ 0x4F }, std::byte{ 0x8D }, std::byte{ 0x34 }, std::byte{ 0x52 },
            std::byte{ 0x49 }, std::byte{ 0xC1 }, std::byte{ 0xE6 }, std::byte{ 0x04 }, std::byte{ 0x4C }, std::byte{ 0x03 }, std::byte{ 0xF1 },
        };

        constexpr std::array<std::byte, 83> packetResourceStageResolutionIdentity{
            std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x0D }, std::byte{ 0xCF }, std::byte{ 0xC3 }, std::byte{ 0xF7 }, std::byte{ 0x00 }, std::byte{ 0xE8 },
            std::byte{ 0xAA }, std::byte{ 0xB8 }, std::byte{ 0x48 }, std::byte{ 0xFF }, std::byte{ 0x48 }, std::byte{ 0x63 }, std::byte{ 0xD0 }, std::byte{ 0x41 },
            std::byte{ 0x89 }, std::byte{ 0x46 }, std::byte{ 0x50 }, std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x05 }, std::byte{ 0x0C }, std::byte{ 0xBD },
            std::byte{ 0x90 }, std::byte{ 0x03 }, std::byte{ 0x48 }, std::byte{ 0x69 }, std::byte{ 0xD2 }, std::byte{ 0x98 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0x48 }, std::byte{ 0x03 }, std::byte{ 0xD0 }, std::byte{ 0x85 }, std::byte{ 0xFF }, std::byte{ 0x74 }, std::byte{ 0x12 },
            std::byte{ 0xFF }, std::byte{ 0xCF }, std::byte{ 0x74 }, std::byte{ 0x09 }, std::byte{ 0xFF }, std::byte{ 0xCF }, std::byte{ 0x75 }, std::byte{ 0x23 },
            std::byte{ 0x8D }, std::byte{ 0x4E }, std::byte{ 0x20 }, std::byte{ 0xEB }, std::byte{ 0x08 }, std::byte{ 0x8D }, std::byte{ 0x4E }, std::byte{ 0x10 },
            std::byte{ 0xEB }, std::byte{ 0x03 }, std::byte{ 0x8D }, std::byte{ 0x4E }, std::byte{ 0x30 }, std::byte{ 0x48 }, std::byte{ 0x63 }, std::byte{ 0xC1 },
            std::byte{ 0x48 }, std::byte{ 0x89 }, std::byte{ 0x94 }, std::byte{ 0xC3 }, std::byte{ 0x28 }, std::byte{ 0x09 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0xB8 }, std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x48 }, std::byte{ 0xD3 }, std::byte{ 0xE0 },
            std::byte{ 0x48 }, std::byte{ 0x09 }, std::byte{ 0x03 },
        };

        constexpr std::array<std::byte, 11> resourceIdRemapIdentity{
            std::byte{ 0x48 }, std::byte{ 0x63 }, std::byte{ 0xC2 },
            std::byte{ 0x8B }, std::byte{ 0x84 }, std::byte{ 0x81 },
            std::byte{ 0xFC }, std::byte{ 0x15 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0xC3 },
        };

        using TechniqueSetupFunction = void(__fastcall*)(
            void* receiver,
            void* pass,
            void* compiledProgram,
            void* techniqueState);
        using PacketResourceStageFunction = void(__fastcall*)(
            void* packetBuilder,
            std::uint32_t slot,
            std::int32_t resourceId,
            std::int32_t auxiliary0,
            std::int32_t auxiliary1,
            std::int32_t auxiliary2);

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

        enum class BindingCaptureFailure : std::uint32_t
        {
            none,
            packetBuilder,
            bindingSlot,
            auxiliaryArguments,
            resourceId,
            remapAddress,
            remappedResourceIndex,
            resourceTableAddress,
            packetSlotAddress,
            packetResourceEntry,
            packetEntryMismatch,
            resolvedShaderResourceView,
            viewVtable,
            viewMethods,
            viewResource,
            textureInterface,
            textureIdentity,
            textureContract,
            qualifiedResourceRetention,
        };

        [[nodiscard]] const char* bindingCaptureFailureName(
            BindingCaptureFailure failure) noexcept
        {
            switch (failure) {
            case BindingCaptureFailure::none:
                return "none";
            case BindingCaptureFailure::packetBuilder:
                return "packetBuilder";
            case BindingCaptureFailure::bindingSlot:
                return "bindingSlot";
            case BindingCaptureFailure::auxiliaryArguments:
                return "auxiliaryArguments";
            case BindingCaptureFailure::resourceId:
                return "resourceId";
            case BindingCaptureFailure::remapAddress:
                return "remapAddress";
            case BindingCaptureFailure::remappedResourceIndex:
                return "remappedResourceIndex";
            case BindingCaptureFailure::resourceTableAddress:
                return "resourceTableAddress";
            case BindingCaptureFailure::packetSlotAddress:
                return "packetSlotAddress";
            case BindingCaptureFailure::packetResourceEntry:
                return "packetResourceEntry";
            case BindingCaptureFailure::packetEntryMismatch:
                return "packetEntryMismatch";
            case BindingCaptureFailure::resolvedShaderResourceView:
                return "resolvedShaderResourceView";
            case BindingCaptureFailure::viewVtable:
                return "viewVtable";
            case BindingCaptureFailure::viewMethods:
                return "viewMethods";
            case BindingCaptureFailure::viewResource:
                return "viewResource";
            case BindingCaptureFailure::textureInterface:
                return "textureInterface";
            case BindingCaptureFailure::textureIdentity:
                return "textureIdentity";
            case BindingCaptureFailure::textureContract:
                return "textureContract";
            case BindingCaptureFailure::qualifiedResourceRetention:
                return "qualifiedResourceRetention";
            }
            return "unknown";
        }

        struct BindingCapturePayload
        {
            std::uintptr_t packetBuilder{};
            std::uint32_t bindingSlot{};
            std::int32_t resourceId{ -1 };
            std::int32_t auxiliary0{};
            std::int32_t auxiliary1{};
            std::int32_t auxiliary2{};
            std::int32_t remappedResourceIndex{ -1 };
            std::uintptr_t resolvedResourceEntry{};
            std::uintptr_t packetResourceEntry{};
            bool packetEntryMatches{};
            std::uintptr_t resolvedShaderResourceView{};
            std::uintptr_t textureIdentity{};
            std::uint32_t textureWidth{};
            std::uint32_t textureHeight{};
            std::uint32_t textureArraySize{};
            std::uint32_t textureFormat{};
            std::uint32_t textureBindFlags{};
            std::uint32_t textureSampleCount{};
            std::uint32_t viewFormat{};
            std::uint32_t viewDimension{};
            std::uint32_t firstArraySlice{};
            std::uint32_t viewArraySize{};
            bool textureContractValid{};
            bool resourceAlreadyQualified{};
        };

        struct PointerPatchOutcome
        {
            bool owned{};
            bool protectionRestored{};
            bool rolledBack{};
        };

        std::mutex lifecycleMutex;
        TechniqueSetupFunction originalTechniqueSetup{};
        PacketResourceStageFunction originalPixelResourcePacketStage{};
        void** techniqueSetupCell{};
        std::uintptr_t pixelShadowPacketCallsite{};
        runtime::ExecutableCallPatch pixelShadowPacketPatch;
        std::byte* executableImage{};
        std::size_t executableImageExtent{};
        std::atomic_bool installed{};
        std::atomic_bool identityVerified{};
        std::atomic_bool bindingIdentityVerified{};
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

        std::atomic_uint64_t bindingCallInvocations{};
        std::atomic_uint64_t bindingCaptureAttempts{};
        std::atomic_uint64_t successfulBindingCaptures{};
        std::atomic_uint64_t rejectedBindingCaptures{};
        std::atomic_bool firstBindingReportQueued{};
        std::atomic_bool firstBindingReportCompleted{};
        std::atomic_uint64_t firstBindingReportQueueFailures{};
        std::atomic_flag bindingCaptureWriter = ATOMIC_FLAG_INIT;
        std::atomic_uint64_t bindingCaptureSequence{};
        std::atomic_uint32_t capturedBindingFailureStage{};
        std::atomic_uintptr_t capturedPacketBuilder{};
        std::atomic_uint32_t capturedBindingSlot{};
        std::atomic_int32_t capturedResourceId{ -1 };
        std::atomic_int32_t capturedAuxiliary0{};
        std::atomic_int32_t capturedAuxiliary1{};
        std::atomic_int32_t capturedAuxiliary2{};
        std::atomic_int32_t capturedRemappedResourceIndex{ -1 };
        std::atomic_uintptr_t capturedResolvedResourceEntry{};
        std::atomic_uintptr_t capturedPacketResourceEntry{};
        std::atomic_bool capturedPacketEntryMatches{};
        std::atomic_uintptr_t capturedResolvedShaderResourceView{};
        std::atomic_uintptr_t capturedTextureIdentity{};
        std::atomic_uint32_t capturedTextureWidth{};
        std::atomic_uint32_t capturedTextureHeight{};
        std::atomic_uint32_t capturedTextureArraySize{};
        std::atomic_uint32_t capturedTextureFormat{};
        std::atomic_uint32_t capturedTextureBindFlags{};
        std::atomic_uint32_t capturedTextureSampleCount{};
        std::atomic_uint32_t capturedViewFormat{};
        std::atomic_uint32_t capturedViewDimension{};
        std::atomic_uint32_t capturedFirstArraySlice{};
        std::atomic_uint32_t capturedViewArraySize{};
        std::atomic_bool capturedTextureContractValid{};
        std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>,
            maximumQualifiedShadowResources> qualifiedShadowResourceOwners;
        std::atomic_size_t qualifiedShadowResourceCount{};
        std::atomic_size_t currentQualifiedShadowResourceIndex{
            invalidQualifiedShadowResourceIndex
        };
        std::atomic_flag qualifiedShadowResourceWriter = ATOMIC_FLAG_INIT;

        void __fastcall hookTechniqueSetup(
            void* receiver,
            void* pass,
            void* compiledProgram,
            void* techniqueState) noexcept;
        void __fastcall hookPixelShadowPacketStage(
            void* packetBuilder,
            std::uint32_t slot,
            std::int32_t resourceId,
            std::int32_t auxiliary0,
            std::int32_t auxiliary1,
            std::int32_t auxiliary2) noexcept;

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

        DWORD WINAPI reportFirstBindingCapture(void*) noexcept
        {
            firstBindingReportCompleted.store(true, std::memory_order_release);
            logDFLightShadowDiagnosticSnapshot("FirstBindingWorker");
            return 0;
        }

        void queueFirstBindingCaptureReport() noexcept
        {
            bool expected = false;
            if (!firstBindingReportQueued.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel,
                    std::memory_order_relaxed)) {
                return;
            }
            if (!QueueUserWorkItem(
                    reportFirstBindingCapture,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                firstBindingReportQueueFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                firstBindingReportQueued.store(
                    false,
                    std::memory_order_release);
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

        [[nodiscard]] bool checkedIndexedOffset(
            std::size_t index,
            std::size_t stride,
            std::size_t tail,
            std::size_t& offset) noexcept
        {
            if (stride != 0 &&
                index >
                    (std::numeric_limits<std::size_t>::max() - tail) /
                        stride) {
                return false;
            }
            offset = index * stride + tail;
            return true;
        }

        template <class T>
        [[nodiscard]] bool readImageValue(
            std::size_t offset,
            T& value) noexcept
        {
            if (!executableImage || offset > executableImageExtent ||
                sizeof(value) > executableImageExtent - offset) {
                return false;
            }
            return readValue(executableImage, offset, value);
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

        [[nodiscard]] bool ownsTechniqueHook() noexcept
        {
            return readPointerCell(techniqueSetupCell) ==
                reinterpret_cast<void*>(&hookTechniqueSetup);
        }

        [[nodiscard]] bool ownsPixelShadowPacketCall() noexcept
        {
            return pixelShadowPacketPatch.ownsCode();
        }

        [[nodiscard]] bool selectQualifiedShadowResource(
            ID3D11ShaderResourceView* resource) noexcept
        {
            if (!resource) {
                return false;
            }

            const auto count = qualifiedShadowResourceCount.load(
                std::memory_order_acquire);
            for (std::size_t index = 0; index < count; ++index) {
                if (qualifiedShadowResourceOwners[index].Get() == resource) {
                    currentQualifiedShadowResourceIndex.store(
                        index,
                        std::memory_order_release);
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] bool retainQualifiedShadowResource(
            ID3D11ShaderResourceView* resource) noexcept
        {
            if (selectQualifiedShadowResource(resource)) {
                return true;
            }
            if (qualifiedShadowResourceWriter.test_and_set(
                    std::memory_order_acquire)) {
                return false;
            }

            bool retained = false;
            auto count = qualifiedShadowResourceCount.load(
                std::memory_order_relaxed);
            for (std::size_t index = 0; index < count; ++index) {
                if (qualifiedShadowResourceOwners[index].Get() == resource) {
                    currentQualifiedShadowResourceIndex.store(
                        index,
                        std::memory_order_release);
                    retained = true;
                    break;
                }
            }
            if (!retained && count < maximumQualifiedShadowResources) {
                qualifiedShadowResourceOwners[count] = resource;
                qualifiedShadowResourceCount.store(
                    count + 1,
                    std::memory_order_release);
                currentQualifiedShadowResourceIndex.store(
                    count,
                    std::memory_order_release);
                retained = true;
            }
            qualifiedShadowResourceWriter.clear(std::memory_order_release);
            return retained;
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
            directionalInvocations.fetch_add(1, std::memory_order_relaxed);

            CapturePayload payload;
            if (!buildCapture(pass, compiledProgram, payload)) {
                rejectedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            publishCapture(payload);
        }

        [[nodiscard]] BindingCaptureFailure buildBindingCapture(
            void* packetBuilder,
            std::uint32_t slot,
            std::int32_t resourceId,
            std::int32_t auxiliary0,
            std::int32_t auxiliary1,
            std::int32_t auxiliary2,
            BindingCapturePayload& payload) noexcept
        {
            payload.packetBuilder =
                reinterpret_cast<std::uintptr_t>(packetBuilder);
            payload.bindingSlot = slot;
            payload.resourceId = resourceId;
            payload.auxiliary0 = auxiliary0;
            payload.auxiliary1 = auxiliary1;
            payload.auxiliary2 = auxiliary2;
            if (!executableImage || !packetBuilder) {
                return BindingCaptureFailure::packetBuilder;
            }
            if (slot != pixelShaderShadowSlot) {
                return BindingCaptureFailure::bindingSlot;
            }
            if (auxiliary0 != 0 || auxiliary1 != 4 || auxiliary2 != 0) {
                return BindingCaptureFailure::auxiliaryArguments;
            }
            if (resourceId < 0) {
                return BindingCaptureFailure::resourceId;
            }

            std::size_t remapOffset{};
            if (!checkedIndexedOffset(
                    static_cast<std::size_t>(resourceId),
                    sizeof(std::int32_t),
                    resourceBindingObjectRva + resourceIdRemapOffset,
                    remapOffset)) {
                return BindingCaptureFailure::remapAddress;
            }
            if (!readImageValue(
                    remapOffset,
                    payload.remappedResourceIndex) ||
                payload.remappedResourceIndex < 0) {
                return BindingCaptureFailure::remappedResourceIndex;
            }

            std::size_t resourceOffset{};
            if (!checkedIndexedOffset(
                    static_cast<std::size_t>(
                        payload.remappedResourceIndex),
                    resourceTableStride,
                    resourceTableRva,
                    resourceOffset) ||
                resourceOffset > executableImageExtent ||
                sizeof(void*) > executableImageExtent - resourceOffset) {
                return BindingCaptureFailure::resourceTableAddress;
            }
            payload.resolvedResourceEntry = reinterpret_cast<std::uintptr_t>(
                executableImage + resourceOffset);

            std::size_t packetSlotOffset{};
            if (!checkedIndexedOffset(
                    slot,
                    sizeof(void*),
                    packetPixelResourceEntryBaseOffset,
                    packetSlotOffset)) {
                return BindingCaptureFailure::packetSlotAddress;
            }
            if (!readValue(
                    packetBuilder,
                    packetSlotOffset,
                    payload.packetResourceEntry) ||
                payload.packetResourceEntry == 0) {
                return BindingCaptureFailure::packetResourceEntry;
            }
            payload.packetEntryMatches =
                payload.packetResourceEntry == payload.resolvedResourceEntry;
            if (!payload.packetEntryMatches) {
                return BindingCaptureFailure::packetEntryMismatch;
            }

            if (!readValue(
                    reinterpret_cast<const void*>(
                        payload.resolvedResourceEntry),
                    0,
                    payload.resolvedShaderResourceView) ||
                payload.resolvedShaderResourceView == 0) {
                return BindingCaptureFailure::resolvedShaderResourceView;
            }

            auto* shaderResourceView =
                reinterpret_cast<ID3D11ShaderResourceView*>(
                    payload.resolvedShaderResourceView);
            if (selectQualifiedShadowResource(shaderResourceView)) {
                payload.textureContractValid = true;
                payload.resourceAlreadyQualified = true;
                return BindingCaptureFailure::none;
            }
            void** viewVtable{};
            void* getResourceMethod{};
            void* getDescriptionMethod{};
            if (!readValue(shaderResourceView, 0, viewVtable) ||
                !viewVtable) {
                return BindingCaptureFailure::viewVtable;
            }
            if (!readValue(
                    viewVtable,
                    7 * sizeof(void*),
                    getResourceMethod) ||
                !readValue(
                    viewVtable,
                    8 * sizeof(void*),
                    getDescriptionMethod) ||
                !isExecutableRange(getResourceMethod, 1) ||
                !isExecutableRange(getDescriptionMethod, 1)) {
                return BindingCaptureFailure::viewMethods;
            }

            Microsoft::WRL::ComPtr<ID3D11Resource> resource;
            shaderResourceView->GetResource(resource.GetAddressOf());
            if (!resource) {
                return BindingCaptureFailure::viewResource;
            }
            Microsoft::WRL::ComPtr<ID3D11Texture2D> texture;
            if (FAILED(resource.As(&texture)) || !texture) {
                return BindingCaptureFailure::textureInterface;
            }
            Microsoft::WRL::ComPtr<IUnknown> identity;
            if (FAILED(texture.As(&identity)) || !identity) {
                return BindingCaptureFailure::textureIdentity;
            }

            D3D11_TEXTURE2D_DESC textureDescription{};
            D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription{};
            texture->GetDesc(&textureDescription);
            shaderResourceView->GetDesc(&viewDescription);
            payload.textureIdentity =
                reinterpret_cast<std::uintptr_t>(identity.Get());
            payload.textureWidth = textureDescription.Width;
            payload.textureHeight = textureDescription.Height;
            payload.textureArraySize = textureDescription.ArraySize;
            payload.textureFormat = textureDescription.Format;
            payload.textureBindFlags = textureDescription.BindFlags;
            payload.textureSampleCount = textureDescription.SampleDesc.Count;
            payload.viewFormat = viewDescription.Format;
            payload.viewDimension = viewDescription.ViewDimension;
            if (viewDescription.ViewDimension ==
                D3D11_SRV_DIMENSION_TEXTURE2DARRAY) {
                payload.firstArraySlice =
                    viewDescription.Texture2DArray.FirstArraySlice;
                payload.viewArraySize =
                    viewDescription.Texture2DArray.ArraySize;
            }
            constexpr std::uint32_t requiredBindFlags =
                D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            payload.textureContractValid =
                textureDescription.Width == expectedShadowWidth &&
                textureDescription.Height == expectedShadowHeight &&
                textureDescription.ArraySize == expectedShadowArraySize &&
                textureDescription.MipLevels == 1 &&
                textureDescription.Format == DXGI_FORMAT_R16_TYPELESS &&
                (textureDescription.BindFlags & requiredBindFlags) ==
                    requiredBindFlags &&
                textureDescription.SampleDesc.Count == 1 &&
                viewDescription.Format == DXGI_FORMAT_R16_UNORM &&
                viewDescription.ViewDimension ==
                    D3D11_SRV_DIMENSION_TEXTURE2DARRAY &&
                viewDescription.Texture2DArray.MostDetailedMip == 0 &&
                viewDescription.Texture2DArray.MipLevels == 1 &&
                viewDescription.Texture2DArray.FirstArraySlice == 0 &&
                viewDescription.Texture2DArray.ArraySize ==
                    expectedShadowArraySize;
            if (!payload.textureContractValid) {
                return BindingCaptureFailure::textureContract;
            }
            if (!retainQualifiedShadowResource(shaderResourceView)) {
                return BindingCaptureFailure::qualifiedResourceRetention;
            }
            return BindingCaptureFailure::none;
        }

        void publishBindingObservation(
            const BindingCapturePayload& payload,
            BindingCaptureFailure failure) noexcept
        {
            if (bindingCaptureWriter.test_and_set(
                    std::memory_order_acquire)) {
                rejectedBindingCaptures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            bindingCaptureSequence.fetch_add(1, std::memory_order_acq_rel);
            capturedBindingFailureStage.store(
                static_cast<std::uint32_t>(failure),
                std::memory_order_relaxed);
            capturedPacketBuilder.store(
                payload.packetBuilder,
                std::memory_order_relaxed);
            capturedBindingSlot.store(
                payload.bindingSlot,
                std::memory_order_relaxed);
            capturedResourceId.store(
                payload.resourceId,
                std::memory_order_relaxed);
            capturedAuxiliary0.store(
                payload.auxiliary0,
                std::memory_order_relaxed);
            capturedAuxiliary1.store(
                payload.auxiliary1,
                std::memory_order_relaxed);
            capturedAuxiliary2.store(
                payload.auxiliary2,
                std::memory_order_relaxed);
            capturedRemappedResourceIndex.store(
                payload.remappedResourceIndex,
                std::memory_order_relaxed);
            capturedResolvedResourceEntry.store(
                payload.resolvedResourceEntry,
                std::memory_order_relaxed);
            capturedPacketResourceEntry.store(
                payload.packetResourceEntry,
                std::memory_order_relaxed);
            capturedPacketEntryMatches.store(
                payload.packetEntryMatches,
                std::memory_order_relaxed);
            capturedResolvedShaderResourceView.store(
                payload.resolvedShaderResourceView,
                std::memory_order_relaxed);
            capturedTextureIdentity.store(
                payload.textureIdentity,
                std::memory_order_relaxed);
            capturedTextureWidth.store(
                payload.textureWidth,
                std::memory_order_relaxed);
            capturedTextureHeight.store(
                payload.textureHeight,
                std::memory_order_relaxed);
            capturedTextureArraySize.store(
                payload.textureArraySize,
                std::memory_order_relaxed);
            capturedTextureFormat.store(
                payload.textureFormat,
                std::memory_order_relaxed);
            capturedTextureBindFlags.store(
                payload.textureBindFlags,
                std::memory_order_relaxed);
            capturedTextureSampleCount.store(
                payload.textureSampleCount,
                std::memory_order_relaxed);
            capturedViewFormat.store(
                payload.viewFormat,
                std::memory_order_relaxed);
            capturedViewDimension.store(
                payload.viewDimension,
                std::memory_order_relaxed);
            capturedFirstArraySlice.store(
                payload.firstArraySlice,
                std::memory_order_relaxed);
            capturedViewArraySize.store(
                payload.viewArraySize,
                std::memory_order_relaxed);
            capturedTextureContractValid.store(
                payload.textureContractValid,
                std::memory_order_relaxed);
            bindingCaptureSequence.fetch_add(1, std::memory_order_release);
            if (failure == BindingCaptureFailure::none) {
                successfulBindingCaptures.fetch_add(
                    1,
                    std::memory_order_release);
            } else {
                rejectedBindingCaptures.fetch_add(
                    1,
                    std::memory_order_release);
            }
            bindingCaptureWriter.clear(std::memory_order_release);
            queueFirstBindingCaptureReport();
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

        void __fastcall hookPixelShadowPacketStage(
            void* packetBuilder,
            std::uint32_t slot,
            std::int32_t resourceId,
            std::int32_t auxiliary0,
            std::int32_t auxiliary1,
            std::int32_t auxiliary2) noexcept
        {
            originalPixelResourcePacketStage(
                packetBuilder,
                slot,
                resourceId,
                auxiliary0,
                auxiliary1,
                auxiliary2);
            bindingCallInvocations.fetch_add(1, std::memory_order_relaxed);
            const auto attempt = bindingCaptureAttempts.fetch_add(
                                     1,
                                     std::memory_order_relaxed) +
                1;
            if (qualifiedShadowResourceCount.load(
                    std::memory_order_acquire) == 0 &&
                attempt > maximumBindingCaptureAttempts) {
                return;
            }

            BindingCapturePayload payload;
            const auto failure = buildBindingCapture(
                packetBuilder,
                slot,
                resourceId,
                auxiliary0,
                auxiliary1,
                auxiliary2,
                payload);
            if (failure == BindingCaptureFailure::none &&
                payload.resourceAlreadyQualified) {
                return;
            }
            publishBindingObservation(payload, failure);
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

        void readPublishedBindingCapture(
            DFLightShadowDiagnosticSnapshot& output) noexcept
        {
            for (std::size_t attempt = 0; attempt < 4; ++attempt) {
                const auto before =
                    bindingCaptureSequence.load(std::memory_order_acquire);
                if ((before & 1u) != 0) {
                    continue;
                }
                output.bindingFailureStage =
                    capturedBindingFailureStage.load(
                        std::memory_order_relaxed);
                output.packetBuilder =
                    capturedPacketBuilder.load(std::memory_order_relaxed);
                output.bindingSlot =
                    capturedBindingSlot.load(std::memory_order_relaxed);
                output.resourceId =
                    capturedResourceId.load(std::memory_order_relaxed);
                output.auxiliary0 =
                    capturedAuxiliary0.load(std::memory_order_relaxed);
                output.auxiliary1 =
                    capturedAuxiliary1.load(std::memory_order_relaxed);
                output.auxiliary2 =
                    capturedAuxiliary2.load(std::memory_order_relaxed);
                output.remappedResourceIndex =
                    capturedRemappedResourceIndex.load(
                        std::memory_order_relaxed);
                output.resolvedResourceEntry =
                    capturedResolvedResourceEntry.load(
                        std::memory_order_relaxed);
                output.packetResourceEntry =
                    capturedPacketResourceEntry.load(
                        std::memory_order_relaxed);
                output.packetEntryMatches =
                    capturedPacketEntryMatches.load(
                        std::memory_order_relaxed);
                output.resolvedShaderResourceView =
                    capturedResolvedShaderResourceView.load(
                        std::memory_order_relaxed);
                output.textureIdentity =
                    capturedTextureIdentity.load(std::memory_order_relaxed);
                output.textureWidth =
                    capturedTextureWidth.load(std::memory_order_relaxed);
                output.textureHeight =
                    capturedTextureHeight.load(std::memory_order_relaxed);
                output.textureArraySize =
                    capturedTextureArraySize.load(std::memory_order_relaxed);
                output.textureFormat =
                    capturedTextureFormat.load(std::memory_order_relaxed);
                output.textureBindFlags =
                    capturedTextureBindFlags.load(std::memory_order_relaxed);
                output.textureSampleCount =
                    capturedTextureSampleCount.load(std::memory_order_relaxed);
                output.viewFormat =
                    capturedViewFormat.load(std::memory_order_relaxed);
                output.viewDimension =
                    capturedViewDimension.load(std::memory_order_relaxed);
                output.firstArraySlice =
                    capturedFirstArraySlice.load(std::memory_order_relaxed);
                output.viewArraySize =
                    capturedViewArraySize.load(std::memory_order_relaxed);
                output.textureContractValid =
                    capturedTextureContractValid.load(
                        std::memory_order_relaxed);
                const auto after =
                    bindingCaptureSequence.load(std::memory_order_acquire);
                if (before == after && (after & 1u) == 0) {
                    output.bindingCaptureStable = true;
                    return;
                }
            }
        }
    }

    bool installDFLightShadowDiagnostic() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        if (installed.load(std::memory_order_acquire)) {
            return ownsTechniqueHook() && ownsPixelShadowPacketCall() &&
                protectionRestored.load(std::memory_order_acquire);
        }
        if (ownsDFLightShadowDiagnosticHook()) {
            return false;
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
            packetSetupRva + packetSetupIdentity.size() >
                executableImageSize ||
            techniqueSetupRva + techniqueSetupIdentity.size() >
                executableImageSize ||
            activeShadowPacketPathRva +
                    activeShadowPacketPathIdentity.size() >
                executableImageSize ||
            pixelShadowPacketCallsiteRva +
                    originalPixelShadowPacketCall.size() >
                executableImageSize ||
            packetForwardBoundaryRva +
                    packetForwardBoundaryIdentity.size() >
                executableImageSize ||
            packetResourceStageLayoutRva +
                    packetResourceStageLayoutIdentity.size() >
                executableImageSize ||
            packetResourceStageResolutionRva +
                    packetResourceStageResolutionIdentity.size() >
                executableImageSize ||
            packetResourceStageRva >= executableImageSize ||
            resourceIdRemapRva + resourceIdRemapIdentity.size() >
                executableImageSize ||
            resourceBindingObjectRva + resourceIdRemapOffset +
                    sizeof(std::int32_t) >
                executableImageSize ||
            resourceTableRva + sizeof(void*) > executableImageSize) {
            logging::critical(
                "DFLight shadow diagnostic rejected invalid Fallout4VR image bounds.");
            return false;
        }

        auto** packetCell = reinterpret_cast<void**>(
            image + dFLightVtableRva + packetSetupSlot * sizeof(void*));
        auto** techniqueCell = reinterpret_cast<void**>(
            image + dFLightVtableRva + techniqueSetupSlot * sizeof(void*));
        auto* expectedPacketSetup = image + packetSetupRva;
        auto* expectedTechnique = image + techniqueSetupRva;
        const auto packetCallsite =
            moduleBase + pixelShadowPacketCallsiteRva;
        const auto expectedPacketResourceStage =
            moduleBase + packetResourceStageRva;
        const auto exactExecutableIdentity = [image](
                                                  std::uintptr_t rva,
                                                  const auto& identity) {
            auto* target = image + rva;
            return isExecutableRange(target, identity.size()) &&
                std::memcmp(
                    target,
                    identity.data(),
                    identity.size()) == 0;
        };
        if (!isReadableRange(packetCell, sizeof(*packetCell)) ||
            readPointerCell(packetCell) != expectedPacketSetup ||
            !isReadableRange(techniqueCell, sizeof(*techniqueCell)) ||
            readPointerCell(techniqueCell) != expectedTechnique ||
            !exactExecutableIdentity(packetSetupRva, packetSetupIdentity) ||
            !exactExecutableIdentity(
                techniqueSetupRva,
                techniqueSetupIdentity) ||
            !exactExecutableIdentity(
                activeShadowPacketPathRva,
                activeShadowPacketPathIdentity) ||
            !exactExecutableIdentity(
                packetForwardBoundaryRva,
                packetForwardBoundaryIdentity) ||
            !exactExecutableIdentity(
                packetResourceStageLayoutRva,
                packetResourceStageLayoutIdentity) ||
            !exactExecutableIdentity(
                packetResourceStageResolutionRva,
                packetResourceStageResolutionIdentity) ||
            !exactExecutableIdentity(
                resourceIdRemapRva,
                resourceIdRemapIdentity) ||
            !runtime::matchesProcessBytes(
                packetCallsite,
                originalPixelShadowPacketCall) ||
            !runtime::callTargets(
                packetCallsite,
                expectedPacketResourceStage) ||
            !isReadableRange(
                image + resourceBindingObjectRva,
                resourceIdRemapOffset + sizeof(std::int32_t))) {
            logging::critical(
                "DFLight shadow diagnostic live VR packet/slot-3 exact-t5 identity gate failed.");
            return false;
        }
        identityVerified.store(true, std::memory_order_release);
        bindingIdentityVerified.store(true, std::memory_order_release);
        originalTechniqueSetup =
            reinterpret_cast<TechniqueSetupFunction>(expectedTechnique);
        originalPixelResourcePacketStage =
            reinterpret_cast<PacketResourceStageFunction>(
                expectedPacketResourceStage);
        techniqueSetupCell = techniqueCell;
        pixelShadowPacketCallsite = packetCallsite;
        executableImage = image;
        executableImageExtent = executableImageSize;
        pixelShadowPacketPatch.configure(
            packetCallsite,
            originalPixelShadowPacketCall);

        const auto techniqueOutcome = patchPointerCell(
            techniqueCell,
            expectedTechnique,
            reinterpret_cast<void*>(&hookTechniqueSetup));
        if (!techniqueOutcome.owned ||
            !techniqueOutcome.protectionRestored) {
            protectionRestored.store(false, std::memory_order_release);
            installed.store(false, std::memory_order_release);
            if (!ownsTechniqueHook()) {
                originalTechniqueSetup = nullptr;
                techniqueSetupCell = nullptr;
            }
            originalPixelResourcePacketStage = nullptr;
            pixelShadowPacketCallsite = 0;
            logging::critical(
                "DFLight slot-3 patch failed (owned={}, protectionRestored={}, rolledBack={}).",
                techniqueOutcome.owned,
                techniqueOutcome.protectionRestored,
                techniqueOutcome.rolledBack);
            return false;
        }

        const auto rollbackTransaction = [&]() noexcept {
            const auto packetCallRestored = pixelShadowPacketPatch.rollback();
            const auto techniqueRollback = patchPointerCell(
                techniqueCell,
                reinterpret_cast<void*>(&hookTechniqueSetup),
                expectedTechnique);
            const auto techniqueStillOwned = ownsTechniqueHook();
            const auto packetCallStillOwned = ownsPixelShadowPacketCall();
            if (!techniqueStillOwned) {
                originalTechniqueSetup = nullptr;
                techniqueSetupCell = nullptr;
            }
            if (!packetCallStillOwned) {
                originalPixelResourcePacketStage = nullptr;
                pixelShadowPacketCallsite = 0;
            }
            protectionRestored.store(false, std::memory_order_release);
            installed.store(false, std::memory_order_release);
            logging::critical(
                "DFLight packet t5 call patch failed; rollback=[packetCallRestored={}, packetCallStillOwned={}, techniqueStillOwned={}, techniqueProtectionRestored={}, techniqueRolledBack={}].",
                packetCallRestored,
                packetCallStillOwned,
                techniqueStillOwned,
                techniqueRollback.protectionRestored,
                techniqueRollback.rolledBack);
        };

        try {
            pixelShadowPacketPatch.markPotentiallyInstalled();
            const auto original = F4SE::GetTrampoline().write_call<5>(
                packetCallsite,
                hookPixelShadowPacketStage);
            const auto captured =
                pixelShadowPacketPatch.captureInstalledBytes();
            if (original != expectedPacketResourceStage || !captured) {
                rollbackTransaction();
                return false;
            }
        } catch (const std::exception& error) {
            rollbackTransaction();
            logging::critical(
                "DFLight packet t5 call patch threw an exception: {}",
                error.what());
            return false;
        } catch (...) {
            rollbackTransaction();
            logging::critical(
                "DFLight packet t5 call patch threw an unknown exception.");
            return false;
        }

        protectionRestored.store(true, std::memory_order_release);
        installed.store(true, std::memory_order_release);
        logging::info(
            "Installed verified Fallout4VR DFLight shadow diagnostics (slot-2 cell=0x{:X}, slot-3 cell=0x{:X}, packet PS t5 callsite=0x{:X}, packet stage=0x{:X}).",
            reinterpret_cast<std::uintptr_t>(packetCell),
            reinterpret_cast<std::uintptr_t>(techniqueCell),
            pixelShadowPacketCallsite,
            expectedPacketResourceStage);
        return true;
    }

    bool ownsDFLightShadowDiagnosticHook() noexcept
    {
        // This is intentionally an any-owned test. A partial installation
        // failure must keep the DLL resident while either the published vtable
        // entry or the executable callsite still targets plugin code.
        return ownsTechniqueHook() || ownsPixelShadowPacketCall();
    }

    DFLightShadowDiagnosticSnapshot
        dFLightShadowDiagnosticSnapshot() noexcept
    {
        DFLightShadowDiagnosticSnapshot result;
        result.installed = installed.load(std::memory_order_acquire);
        result.techniqueVtableOwned = ownsTechniqueHook();
        result.bindingCallOwned = ownsPixelShadowPacketCall();
        result.vtableOwned = result.techniqueVtableOwned;
        result.identityVerified =
            identityVerified.load(std::memory_order_acquire);
        result.bindingIdentityVerified =
            bindingIdentityVerified.load(std::memory_order_acquire);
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
        result.bindingCallInvocations =
            bindingCallInvocations.load(std::memory_order_relaxed);
        result.bindingCaptureAttempts =
            bindingCaptureAttempts.load(std::memory_order_relaxed);
        result.rejectedBindingCaptures =
            rejectedBindingCaptures.load(std::memory_order_relaxed);
        result.firstBindingReportQueued =
            firstBindingReportQueued.load(std::memory_order_acquire);
        result.firstBindingReportCompleted =
            firstBindingReportCompleted.load(std::memory_order_acquire);
        result.firstBindingReportQueueFailures =
            firstBindingReportQueueFailures.load(std::memory_order_relaxed);
        readPublishedBindingCapture(result);
        result.successfulBindingCaptures =
            successfulBindingCaptures.load(std::memory_order_acquire);
        if (result.bindingCaptureStable &&
            result.successfulBindingCaptures != 0 &&
            result.textureIdentity != 0) {
            const auto resourceSnapshot =
                shadowResourceDiagnosticSnapshot();
            for (std::size_t index = 0;
                 index < resourceSnapshot.resources.size();
                 ++index) {
                const auto& resource = resourceSnapshot.resources[index];
                if (resource.observed &&
                    resource.identity == result.textureIdentity) {
                    result.resourceCensusMatched = true;
                    result.resourceCensusIndex =
                        static_cast<std::uint32_t>(index);
                    break;
                }
            }
        }
        return result;
    }

    bool acquireQualifiedDFLightShadowResource(
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output) noexcept
    {
        const auto index = currentQualifiedShadowResourceIndex.load(
            std::memory_order_acquire);
        const auto count = qualifiedShadowResourceCount.load(
            std::memory_order_acquire);
        if (index >= count || index >= maximumQualifiedShadowResources) {
            output.Reset();
            return false;
        }
        output = qualifiedShadowResourceOwners[index];
        return true;
    }

    bool acquireDFLightShadowProjection(
        DFLightShadowProjectionSnapshot& output) noexcept
    {
        output = {};
        if (successfulCaptures.load(std::memory_order_acquire) == 0) {
            return false;
        }

        for (std::size_t attempt = 0; attempt < 4; ++attempt) {
            const auto before = captureSequence.load(std::memory_order_acquire);
            if ((before & 1u) != 0) {
                continue;
            }

            output.descriptor =
                capturedDescriptor.load(std::memory_order_relaxed);
            output.matrixFiniteMask =
                capturedMatrixFiniteMask.load(std::memory_order_relaxed);
            output.matrixNonZeroMask =
                capturedMatrixNonZeroMask.load(std::memory_order_relaxed);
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

            const auto after = captureSequence.load(std::memory_order_acquire);
            if (before == after && (after & 1u) == 0) {
                constexpr std::uint32_t requiredMatrices =
                    (1u << 0) | (1u << 1) |
                    (1u << dFLightCascadeCount) |
                    (1u << (dFLightCascadeCount + 1));
                output.captureId = after >> 1;
                output.stable =
                    (output.matrixFiniteMask & requiredMatrices) ==
                        requiredMatrices &&
                    (output.matrixNonZeroMask & requiredMatrices) ==
                        requiredMatrices;
                return output.stable;
            }
        }
        output = {};
        return false;
    }

    void logDFLightShadowDiagnosticSnapshot(const char* trigger) noexcept
    {
        const auto snapshot = dFLightShadowDiagnosticSnapshot();
        logging::info(
            "DFLight shadow snapshot [{}]: installed={}, owned=[all={},techniqueVtable={},bindingCall={}], identity=[technique={},bindingCall={},protectionRestored={}], stable={}, invocations={}, directional={}, captures={}, rejected={}, contended={}, reportQueued={}, reportCompleted={}, reportQueueFailures={}, descriptor=0x{:08X}, metadata=0x{:X}, constantGroup=0x{:X}, staging=0x{:X}, locations=[splitBlend={},splitDistances={},matrices={},projection={}], valid=[{},{},{}], splitBlend=[{},{},{},{}], splitDistances=[{},{},{},{}], projection=[{},{},{},{}].",
            trigger ? trigger : "unknown",
            snapshot.installed,
            snapshot.techniqueVtableOwned && snapshot.bindingCallOwned,
            snapshot.techniqueVtableOwned,
            snapshot.bindingCallOwned,
            snapshot.identityVerified,
            snapshot.bindingIdentityVerified,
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
        logging::info(
            "DFLight t5 packet [{}]: stable={}, packetCallInvocations={}, attempts={}, captures={}, rejected={}, reportQueued={}, reportCompleted={}, reportQueueFailures={}, failure=[{},{}], packetBuilder=0x{:X}, slot={}, auxiliary=[{},{},{}], resourceId={}, remapped={}, resolvedEntry=0x{:X}, packetEntry=0x{:X}, packetEntryMatches={}, srv=0x{:X}, texture=0x{:X}, textureDesc=[{}x{}x{},format={},bind=0x{:X},samples={}], viewDesc=[format={},dimension={},firstSlice={},arraySize={}], contractValid={}, censusMatched={}, censusIndex={}.",
            trigger ? trigger : "unknown",
            snapshot.bindingCaptureStable,
            snapshot.bindingCallInvocations,
            snapshot.bindingCaptureAttempts,
            snapshot.successfulBindingCaptures,
            snapshot.rejectedBindingCaptures,
            snapshot.firstBindingReportQueued,
            snapshot.firstBindingReportCompleted,
            snapshot.firstBindingReportQueueFailures,
            snapshot.bindingFailureStage,
            bindingCaptureFailureName(
                static_cast<BindingCaptureFailure>(
                    snapshot.bindingFailureStage)),
            snapshot.packetBuilder,
            snapshot.bindingSlot,
            snapshot.auxiliary0,
            snapshot.auxiliary1,
            snapshot.auxiliary2,
            snapshot.resourceId,
            snapshot.remappedResourceIndex,
            snapshot.resolvedResourceEntry,
            snapshot.packetResourceEntry,
            snapshot.packetEntryMatches,
            snapshot.resolvedShaderResourceView,
            snapshot.textureIdentity,
            snapshot.textureWidth,
            snapshot.textureHeight,
            snapshot.textureArraySize,
            snapshot.textureFormat,
            snapshot.textureBindFlags,
            snapshot.textureSampleCount,
            snapshot.viewFormat,
            snapshot.viewDimension,
            snapshot.firstArraySlice,
            snapshot.viewArraySize,
            snapshot.textureContractValid,
            snapshot.resourceCensusMatched,
            snapshot.resourceCensusIndex);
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
