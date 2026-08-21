#include "PCH.h"

#include "render/DFLightShadowDiagnostic.h"
#include "render/GfsdkDescriptors.h"
#include "render/GfsdkResourceProbe.h"
#include "render/ShadowResourceDiagnostic.h"
#include "render/StereoCamera.h"

#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <d3d11.h>
#include <wrl/client.h>

#include <algorithm>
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
        // selected resource into the packet's pixel-stage t5 entry. The later
        // exact call at 0x1429227AC inserts DFLight's own reconstruction depth
        // into pixel-stage t3; it does not dominate the t5 call.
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
        constexpr std::uintptr_t pixelDepthPacketPathRva = 0x02922780;
        constexpr std::uintptr_t pixelDepthPacketCallsiteRva = 0x029227AC;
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
        constexpr std::size_t pixelShaderDepthSlot = 3;
        constexpr std::size_t pixelShaderShadowSlot = 5;
        constexpr std::uint32_t expectedShadowWidth = 8192;
        constexpr std::uint32_t expectedShadowHeight = 8192;
        // Raw VR packet construction stages the active cascade resource at
        // t5. Runtime proves that view can expose only the two active slices
        // even though the compiled DFLight ABI reserves four cascade slots.
        constexpr std::uint32_t minimumShadowArraySize = 2;
        constexpr std::uint32_t maximumShadowArraySize = 4;
        constexpr std::array<std::uint8_t, 5> originalPixelShadowPacketCall{
            0xE8, 0xC7, 0xD5, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 5> originalPixelDepthPacketCall{
            0xE8, 0x0F, 0xD4, 0x00, 0x00
        };

        // Raw slot-3 disassembly establishes these compiled-program and
        // constant-staging fields. Metadata bytes are float offsets into the
        // staging array; 0xFF means the compiled permutation omitted a value.
        constexpr std::size_t compiledMetadataOffset = 0x78;
        constexpr std::size_t compiledConstantGroupOffset = 0x160;
        constexpr std::size_t constantGroupStagingOffset = 0x10;
        constexpr std::size_t viewportScaleMetadataOffset = 0x58;
        constexpr std::size_t splitBlendMetadataOffset = 0x5F;
        constexpr std::size_t splitDistanceMetadataOffset = 0x60;
        constexpr std::size_t matrixMetadataOffset = 0x61;
        constexpr std::size_t shadowFilterMetadataOffset = 0x62;
        constexpr std::size_t projectionMetadataOffset = 0x63;
        constexpr std::size_t depthUvScaleMetadataOffset = 0x67;
        constexpr std::size_t techniqueOriginOffset = 0x390;
        constexpr std::size_t passShadowContextHandleOffset = 0x38;
        constexpr std::size_t inlineProducerViewOwnerOffset = 0x0;
        constexpr std::size_t inlineProducerViewProviderOffset = 0xB8;
        constexpr std::size_t inlineProducerViewDispatchOffset = 0x20;
        constexpr std::size_t inlineProducerBaseTransformOffset = 0x250;
        constexpr std::size_t inlineProducerSourceVectorStride = 0x0C;
        constexpr std::uint32_t alternateInlineProducerDescriptorMask =
            0x01000000;
        constexpr std::size_t originComponentCount = 3;
        constexpr std::size_t originFloatCount =
            dFLightEyeCount * originComponentCount;
        constexpr std::uint8_t omittedConstantLocation = 0xFF;
        constexpr std::size_t matrixFloatCount = dFLightEyeCount *
            dFLightCascadeCount * dFLightMatrixRowCount *
            dFLightMatrixColumnCount;
        // The live producer advertises cascade mask 0x3. Both active cascades
        // must be initialized for both eyes before a capture can be published.
        // Keeping the producer and consumer on this single mask prevents an
        // early slot-3 call from publishing partially initialized staging.
        constexpr std::uint32_t activeCascadeMatrixMask =
            (1u << 0) | (1u << 1) |
            (1u << dFLightCascadeCount) |
            (1u << (dFLightCascadeCount + 1));
        constexpr std::size_t stereoInverseFloatCount =
            dFLightEyeCount * 16;
        constexpr std::size_t stereoPrimaryInverseFloatCount = 16;
        constexpr std::size_t stereoOriginFloatCount =
            dFLightEyeCount * 4;
        constexpr std::size_t auxiliaryFloatCount = 4;
        constexpr std::size_t activeShadowCascadeCount = 2;
        constexpr std::size_t shadowProjectionFloatCount =
            activeShadowCascadeCount * 4;
        constexpr std::size_t nativeScaleFloatCount = 2;
        constexpr std::uint64_t maximumBindingCaptureAttempts = 16;
        constexpr std::size_t maximumQualifiedShadowResources = 8;
        constexpr std::size_t maximumQualifiedDepthResources = 8;
        constexpr std::size_t maximumQualifiedComparisonSamplers = 8;
        constexpr std::size_t maximumQualifiedNativeConstantBuffers = 8;
        constexpr std::size_t maximumVerifiedVrDFLightPixelShaders = 8;
        constexpr std::size_t invalidQualifiedShadowResourceIndex =
            maximumQualifiedShadowResources;
        constexpr std::size_t invalidQualifiedDepthResourceIndex =
            maximumQualifiedDepthResources;
        constexpr std::size_t invalidQualifiedComparisonSamplerIndex =
            maximumQualifiedComparisonSamplers;
        constexpr std::size_t invalidQualifiedNativeConstantBufferIndex =
            maximumQualifiedNativeConstantBuffers;
        constexpr std::size_t invalidVerifiedVrDFLightPixelShaderIndex =
            maximumVerifiedVrDFLightPixelShaders;
        constexpr float nonZeroThreshold = 1.0e-7f;
        constexpr float maximumOriginMagnitude = 1.0e8f;
        constexpr float maximumNativeScale = 16.0f;
        constexpr float maximumShadowTexelScale = 1.0f;
        // Exact verified Shaders012_VR DFLight PS checksum
        // 12280787D2A5110C820F433751C84648 declares CB2[46]. EYEINDEX
        // selects direction from registers 1/2; register 3 is shared RGB.
        constexpr std::size_t directionalLightViewportRegister = 0;
        constexpr std::size_t directionalLightFirstEyeRegister = 1;
        constexpr std::size_t directionalLightSecondEyeRegister = 2;
        constexpr std::size_t directionalLightColorRegister = 3;
        constexpr std::size_t directionalLightRegisterComponents = 4;
        constexpr std::size_t directionalLightCapturedRegisterCount = 4;
        constexpr std::size_t directionalLightCapturedFloatCount =
            directionalLightCapturedRegisterCount *
            directionalLightRegisterComponents;
        constexpr float minimumDirectionalLightNorm = 1.0e-4f;
        constexpr float maximumDirectionalLightNorm = 4.0f;
        constexpr float maximumDirectionalLightColor = 1.0e6f;

        enum class DirectionalLightCapturePhase : std::uint32_t
        {
            idle,
            copyIssued,
            complete,
            failed
        };

        // Fallout4VR.exe 1.2.72.0, raw slot-3 instructions
        // 0x14292286F..0x142922902. Metadata byte +0x58 selects the two-float
        // native pixel-to-viewport scale in constant-group staging. The
        // selected render-dimension record at parameter 4 +0x1C supplies the
        // width and height used by the exact reciprocal calculation.
        constexpr std::uintptr_t viewportScaleIdentityRva = 0x0292286F;
        constexpr std::array<std::byte, 148> viewportScaleIdentity{
            std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0x45 }, std::byte{ 0x58 }, std::byte{ 0x4C }, std::byte{ 0x8B }, std::byte{ 0x4B },
            std::byte{ 0x60 }, std::byte{ 0x4C }, std::byte{ 0x8B }, std::byte{ 0x93 }, std::byte{ 0xE0 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0xB3 }, std::byte{ 0x60 }, std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x44 },
            std::byte{ 0x89 }, std::byte{ 0x7D }, std::byte{ 0xB0 }, std::byte{ 0x4C }, std::byte{ 0x89 }, std::byte{ 0x4D }, std::byte{ 0x10 }, std::byte{ 0x4C },
            std::byte{ 0x89 }, std::byte{ 0x6C }, std::byte{ 0x24 }, std::byte{ 0x58 }, std::byte{ 0x4C }, std::byte{ 0x89 }, std::byte{ 0x55 }, std::byte{ 0xD0 },
            std::byte{ 0x4C }, std::byte{ 0x8D }, std::byte{ 0x1D }, std::byte{ 0x72 }, std::byte{ 0x97 }, std::byte{ 0xF8 }, std::byte{ 0x00 }, std::byte{ 0x48 },
            std::byte{ 0x89 }, std::byte{ 0x74 }, std::byte{ 0x24 }, std::byte{ 0x60 }, std::byte{ 0x3C }, std::byte{ 0xFF }, std::byte{ 0x74 }, std::byte{ 0x5C },
            std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x15 }, std::byte{ 0xC9 }, std::byte{ 0xAD }, std::byte{ 0xF8 }, std::byte{ 0x00 },
            std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0x56 }, std::byte{ 0x10 }, std::byte{ 0x44 }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0xC0 },
            std::byte{ 0x49 }, std::byte{ 0x63 }, std::byte{ 0x46 }, std::byte{ 0x1C }, std::byte{ 0x0F }, std::byte{ 0x57 }, std::byte{ 0xC9 }, std::byte{ 0x41 },
            std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0xC6 }, std::byte{ 0x48 }, std::byte{ 0xC1 }, std::byte{ 0xE0 }, std::byte{ 0x05 }, std::byte{ 0x42 },
            std::byte{ 0x8B }, std::byte{ 0x4C }, std::byte{ 0x18 }, std::byte{ 0x04 }, std::byte{ 0x42 }, std::byte{ 0x8B }, std::byte{ 0x04 }, std::byte{ 0x18 },
            std::byte{ 0xF3 }, std::byte{ 0x48 }, std::byte{ 0x0F }, std::byte{ 0x2A }, std::byte{ 0xC8 }, std::byte{ 0x8B }, std::byte{ 0xC1 }, std::byte{ 0xF3 },
            std::byte{ 0x0F }, std::byte{ 0x59 }, std::byte{ 0x0D }, std::byte{ 0x96 }, std::byte{ 0xAD }, std::byte{ 0xF8 }, std::byte{ 0x00 }, std::byte{ 0xF3 },
            std::byte{ 0x0F }, std::byte{ 0x5E }, std::byte{ 0xC1 }, std::byte{ 0x0F }, std::byte{ 0x57 }, std::byte{ 0xC9 }, std::byte{ 0xF3 }, std::byte{ 0x48 },
            std::byte{ 0x0F }, std::byte{ 0x2A }, std::byte{ 0xC9 }, std::byte{ 0xF3 }, std::byte{ 0x42 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x04 },
            std::byte{ 0x82 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x59 }, std::byte{ 0xCA }, std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0x28 },
            std::byte{ 0xC6 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x5E }, std::byte{ 0xC1 }, std::byte{ 0xF3 }, std::byte{ 0x42 }, std::byte{ 0x0F },
            std::byte{ 0x11 }, std::byte{ 0x44 }, std::byte{ 0x82 }, std::byte{ 0x04 }
        };

        // Raw 0x142922903..0x14292293F stages a four-float scale through
        // metadata byte +0x67. The exact descriptor-0x01200202 PS consumes its
        // xy pair as CB2[27].xy before sampling t3.
        constexpr std::uintptr_t depthUvScaleIdentityRva = 0x02922903;
        constexpr std::array<std::byte, 61> depthUvScaleIdentity{
            std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0x45 }, std::byte{ 0x67 }, std::byte{ 0x45 }, std::byte{ 0x0F }, std::byte{ 0x57 },
            std::byte{ 0xFF }, std::byte{ 0x3C }, std::byte{ 0xFF }, std::byte{ 0x74 }, std::byte{ 0x30 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x10 },
            std::byte{ 0x05 }, std::byte{ 0x5C }, std::byte{ 0xAD }, std::byte{ 0xF8 }, std::byte{ 0x00 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x10 },
            std::byte{ 0x0D }, std::byte{ 0x58 }, std::byte{ 0xAD }, std::byte{ 0xF8 }, std::byte{ 0x00 }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0xC8 },
            std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0x46 }, std::byte{ 0x10 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x04 },
            std::byte{ 0x88 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x4C }, std::byte{ 0x88 }, std::byte{ 0x04 }, std::byte{ 0xF3 },
            std::byte{ 0x44 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x7C }, std::byte{ 0x88 }, std::byte{ 0x08 }, std::byte{ 0xF3 }, std::byte{ 0x44 },
            std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x7C }, std::byte{ 0x88 }, std::byte{ 0x0C }
        };

        // Raw 0x142923702..0x14292377E stages reciprocal shadow-map
        // dimensions through metadata byte +0x62. The exact descriptor
        // 0x01200202 PS consumes component z as CB2[20].z and expands it to a
        // six-texel comparison footprint.
        constexpr std::uintptr_t shadowFilterIdentityRva = 0x02923702;
        constexpr std::array<std::byte, 125> shadowFilterIdentity{
            std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0x45 }, std::byte{ 0x62 }, std::byte{ 0x4C }, std::byte{ 0x89 }, std::byte{ 0x64 },
            std::byte{ 0x24 }, std::byte{ 0x40 }, std::byte{ 0x3C }, std::byte{ 0xFF }, std::byte{ 0x74 }, std::byte{ 0x6F }, std::byte{ 0x0F }, std::byte{ 0xB6 },
            std::byte{ 0xC8 }, std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0x46 }, std::byte{ 0x10 }, std::byte{ 0x0F }, std::byte{ 0x57 }, std::byte{ 0xC0 },
            std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x14 }, std::byte{ 0x88 }, std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0x87 }, std::byte{ 0x98 },
            std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0x49 }, std::byte{ 0x4D },
            std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0xCE }, std::byte{ 0x48 }, std::byte{ 0x69 }, std::byte{ 0xC9 }, std::byte{ 0x10 },
            std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x48 }, std::byte{ 0x63 }, std::byte{ 0x4C }, std::byte{ 0x01 }, std::byte{ 0x60 },
            std::byte{ 0x4C }, std::byte{ 0x8D }, std::byte{ 0x05 }, std::byte{ 0xCF }, std::byte{ 0x88 }, std::byte{ 0xF8 }, std::byte{ 0x00 }, std::byte{ 0x48 },
            std::byte{ 0x8D }, std::byte{ 0x04 }, std::byte{ 0x49 }, std::byte{ 0x48 }, std::byte{ 0x89 }, std::byte{ 0x54 }, std::byte{ 0x24 }, std::byte{ 0x40 },
            std::byte{ 0x41 }, std::byte{ 0x8B }, std::byte{ 0x8C }, std::byte{ 0xC0 }, std::byte{ 0x04 }, std::byte{ 0x12 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x41 }, std::byte{ 0x8B }, std::byte{ 0x84 }, std::byte{ 0xC0 }, std::byte{ 0x00 }, std::byte{ 0x12 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0xF3 }, std::byte{ 0x48 }, std::byte{ 0x0F }, std::byte{ 0x2A }, std::byte{ 0xC0 }, std::byte{ 0x8B }, std::byte{ 0xC1 }, std::byte{ 0xF3 },
            std::byte{ 0x0F }, std::byte{ 0x5E }, std::byte{ 0xC8 }, std::byte{ 0x0F }, std::byte{ 0x57 }, std::byte{ 0xC0 }, std::byte{ 0xF3 }, std::byte{ 0x48 },
            std::byte{ 0x0F }, std::byte{ 0x2A }, std::byte{ 0xC1 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x4A }, std::byte{ 0x08 },
            std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0xCE }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x5E }, std::byte{ 0xC8 },
            std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x4A }, std::byte{ 0x0C }
        };

        // Raw 0x142923AD8..0x142923B53 stages the first four-float cascade
        // projection record through metadata byte +0x63. The subsequent loop
        // emits the same record for the remaining cascades. Components z/w are
        // the exact receiver-depth range used by the native comparison bias.
        constexpr std::uintptr_t shadowProjectionIdentityRva = 0x02923AD8;
        constexpr std::array<std::byte, 124> shadowProjectionIdentity{
            std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0x45 }, std::byte{ 0x63 }, std::byte{ 0x4C }, std::byte{ 0x8B }, std::byte{ 0x4C },
            std::byte{ 0x24 }, std::byte{ 0x60 }, std::byte{ 0x3C }, std::byte{ 0xFF }, std::byte{ 0x74 }, std::byte{ 0x6E }, std::byte{ 0x41 }, std::byte{ 0x0F },
            std::byte{ 0xB6 }, std::byte{ 0x4E }, std::byte{ 0x4D }, std::byte{ 0x49 }, std::byte{ 0x8B }, std::byte{ 0x51 }, std::byte{ 0x10 }, std::byte{ 0x44 },
            std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0xC0 }, std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0x87 }, std::byte{ 0x98 }, std::byte{ 0x01 },
            std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x48 }, std::byte{ 0x69 }, std::byte{ 0xC9 }, std::byte{ 0x10 }, std::byte{ 0x01 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0x48 }, std::byte{ 0x8B }, std::byte{ 0x4C }, std::byte{ 0x01 }, std::byte{ 0x40 }, std::byte{ 0x48 }, std::byte{ 0x8B },
            std::byte{ 0x81 }, std::byte{ 0xA0 }, std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x10 },
            std::byte{ 0x60 }, std::byte{ 0x04 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x68 }, std::byte{ 0x08 }, std::byte{ 0xF3 },
            std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x50 }, std::byte{ 0x0C }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x40 },
            std::byte{ 0x18 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x5C }, std::byte{ 0x20 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x10 },
            std::byte{ 0x58 }, std::byte{ 0x10 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x48 }, std::byte{ 0x14 }, std::byte{ 0xF3 },
            std::byte{ 0x0F }, std::byte{ 0x5C }, std::byte{ 0xEA }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x44 }, std::byte{ 0x24 },
            std::byte{ 0x38 }, std::byte{ 0xF3 }, std::byte{ 0x42 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x24 }, std::byte{ 0x82 }, std::byte{ 0xF3 },
            std::byte{ 0x42 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x6C }, std::byte{ 0x82 }, std::byte{ 0x04 }, std::byte{ 0xF3 }, std::byte{ 0x42 },
            std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x5C }, std::byte{ 0x82 }, std::byte{ 0x08 }, std::byte{ 0xF3 }, std::byte{ 0x42 }, std::byte{ 0x0F },
            std::byte{ 0x11 }, std::byte{ 0x4C }, std::byte{ 0x82 }, std::byte{ 0x0C }
        };

        // Fallout4VR.exe 1.2.72.0 raw slot-3 instructions identify both
        // metadata +0x61 producer branches. Descriptor 0x01200202 has bit 18
        // clear, so the first branch stores a zero selector and is skipped at
        // 0x14292389A. Its bit 24 is set, selecting the alternate producer:
        // [pass+0x38] -> [0] -> [+0xB8], vslot 4. The alternate branch uses
        // the shared +0x250 transform and paired +0x390 origin vectors, then
        // writes its three-row matrix blocks to the metadata-selected staging
        // location. These disjoint identities gate every producer read below.
        constexpr std::uintptr_t inlineProducerProviderIdentityRva =
            0x02922F27;
        constexpr std::array<std::uint8_t, 45>
            inlineProducerProviderIdentity{
                0x4D, 0x8B, 0x44, 0x24, 0x38, 0x41, 0x0F, 0x28,
                0xD6, 0x49, 0x8B, 0x00, 0x48, 0x8B, 0x90, 0xB8,
                0x00, 0x00, 0x00, 0x49, 0x8B, 0x86, 0xC0, 0x03,
                0x00, 0x00, 0x48, 0x8B, 0x88, 0xA0, 0x01, 0x00,
                0x00, 0x41, 0x8B, 0xC7, 0x48, 0x89, 0x55, 0xE0,
                0x25, 0x00, 0x00, 0x04, 0x00
            };
        constexpr std::uintptr_t inlineProducerBit18RouteIdentityRva =
            0x02922F4F;
        constexpr std::array<std::uint8_t, 95>
            inlineProducerBit18RouteIdentity{
                0x25, 0x00, 0x00, 0x04, 0x00, 0x89, 0x45, 0xD0,
                0xF3, 0x44, 0x0F, 0x10, 0x49, 0x14, 0x41, 0x0F,
                0x28, 0xC1, 0x45, 0x0F, 0x28, 0xF9, 0xF3, 0x0F,
                0x5C, 0x41, 0x10, 0xF3, 0x44, 0x0F, 0x59, 0x79,
                0x10, 0xB9, 0x02, 0x00, 0x00, 0x00, 0xF3, 0x0F,
                0x5E, 0xD0, 0x41, 0x0F, 0x28, 0xC1, 0xF3, 0x41,
                0x0F, 0x59, 0xC1, 0xF3, 0x44, 0x0F, 0x59, 0xFA,
                0xF3, 0x0F, 0x11, 0x55, 0x10, 0xF3, 0x0F, 0x59,
                0xC2, 0xF3, 0x41, 0x0F, 0x5C, 0xC7, 0xF3, 0x41,
                0x0F, 0x5E, 0xC1, 0x0F, 0x28, 0xC8, 0x0F, 0xC6,
                0xC9, 0x00, 0x0F, 0x5D, 0x0D, 0x78, 0xC5, 0x79,
                0x00, 0x0F, 0x84, 0x75, 0x01, 0x00, 0x00
            };
        constexpr std::uintptr_t inlineProducerZeroFlagIdentityRva =
            0x02923123;
        constexpr std::array<std::uint8_t, 14>
            inlineProducerZeroFlagIdentity{
                0xC6, 0x85, 0x80, 0x02, 0x00, 0x00, 0x00, 0x41,
                0x0F, 0xBA, 0xE7, 0x19, 0x0F, 0x83
            };
        constexpr std::uintptr_t inlineProducerSelectionIdentityRva =
            0x0292377F;
        constexpr std::array<std::uint8_t, 42>
            inlineProducerSelectionIdentity{
                0x41, 0x0F, 0xB6, 0x45, 0x61, 0x3C, 0xFF, 0x74,
                0x0D, 0x0F, 0xB6, 0xC8, 0x48, 0x8B, 0x46, 0x10,
                0x48, 0x8D, 0x34, 0x88, 0xEB, 0x07, 0x48, 0x8D,
                0x35, 0xA4, 0x36, 0xF6, 0x03, 0x41, 0x8B, 0xD7,
                0xB9, 0x09, 0x00, 0x00, 0x00, 0xE8, 0x27, 0xBC,
                0x00, 0x00
            };
        constexpr std::uintptr_t inlineProducerSourceIdentityRva =
            0x029237AD;
        constexpr std::array<std::uint8_t, 237>
            inlineProducerSourceIdentity{
                0xF3, 0x41, 0x0F, 0x10, 0x86, 0x90, 0x03, 0x00,
                0x00, 0xF3, 0x41, 0x0F, 0x10, 0x8E, 0x94, 0x03,
                0x00, 0x00, 0x45, 0x0F, 0x28, 0x96, 0x50, 0x02,
                0x00, 0x00, 0x41, 0x0F, 0x28, 0x96, 0x70, 0x02,
                0x00, 0x00, 0x45, 0x0F, 0x28, 0xDA, 0xC1, 0xE3,
                0x02, 0x89, 0x5D, 0xD0, 0xF3, 0x0F, 0x11, 0x44,
                0x24, 0x20, 0xF3, 0x41, 0x0F, 0x10, 0x86, 0x98,
                0x03, 0x00, 0x00, 0xF3, 0x0F, 0x11, 0x4C, 0x24,
                0x24, 0xF3, 0x0F, 0x11, 0x44, 0x24, 0x28, 0xF3,
                0x41, 0x0F, 0x10, 0x86, 0x9C, 0x03, 0x00, 0x00,
                0x0F, 0x28, 0x4C, 0x24, 0x20, 0x0F, 0x29, 0x8D,
                0x90, 0x00, 0x00, 0x00, 0xF3, 0x41, 0x0F, 0x10,
                0x8E, 0xA0, 0x03, 0x00, 0x00, 0xF3, 0x0F, 0x11,
                0x44, 0x24, 0x20, 0xF3, 0x41, 0x0F, 0x10, 0x86,
                0xA4, 0x03, 0x00, 0x00, 0xF3, 0x0F, 0x11, 0x44,
                0x24, 0x28, 0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x24,
                0x41, 0x0F, 0x28, 0x86, 0x60, 0x02, 0x00, 0x00,
                0x0F, 0x28, 0x4C, 0x24, 0x20, 0x44, 0x0F, 0xC6,
                0xD8, 0x44, 0x44, 0x0F, 0xC6, 0xD0, 0xEE, 0x41,
                0x0F, 0x28, 0x86, 0x80, 0x02, 0x00, 0x00, 0x0F,
                0x29, 0x8D, 0xA0, 0x00, 0x00, 0x00, 0x0F, 0x28,
                0xCA, 0x0F, 0xC6, 0xC8, 0x44, 0x0F, 0xC6, 0xD0,
                0xEE, 0x45, 0x0F, 0x28, 0xE3, 0x45, 0x0F, 0x28,
                0xEA, 0x44, 0x0F, 0xC6, 0xE1, 0x88, 0x44, 0x0F,
                0xC6, 0xD9, 0xDD, 0x44, 0x0F, 0xC6, 0xEA, 0x88,
                0x44, 0x0F, 0x29, 0xA5, 0xD0, 0x00, 0x00, 0x00,
                0x44, 0x0F, 0x29, 0x9D, 0xE0, 0x00, 0x00, 0x00,
                0x44, 0x0F, 0x29, 0xAD, 0xF0, 0x00, 0x00, 0x00,
                0x44, 0x0F, 0xC6, 0xD2, 0xDD, 0x44, 0x0F, 0x29,
                0x95, 0x00, 0x01, 0x00, 0x00
            };
        constexpr std::uintptr_t inlineProducerViewIdentityRva =
            0x02923DF0;
        constexpr std::array<std::uint8_t, 16> inlineProducerViewIdentity{
            0x48, 0x8B, 0x07, 0x8B, 0xD1, 0x4C, 0x8D, 0x44,
            0x24, 0x70, 0x48, 0x8B, 0xCF, 0xFF, 0x50, 0x20
        };
        constexpr std::uintptr_t inlineProducerBit24RouteIdentityRva =
            0x02923D0F;
        constexpr std::array<std::uint8_t, 11>
            inlineProducerBit24RouteIdentity{
                0x41, 0x0F, 0xBA, 0xE7, 0x18, 0x0F, 0x83, 0xAD,
                0x05, 0x00, 0x00
            };
        constexpr std::uintptr_t inlineProducerOutputIdentityRva =
            0x02923F02;
        constexpr std::array<std::uint8_t, 48> inlineProducerOutputIdentity{
            0x0F, 0xC6, 0xC8, 0x88, 0x0F, 0xC6, 0xD0, 0xDD,
            0x44, 0x0F, 0xC6, 0xCC, 0x88, 0x0F, 0x29, 0x0C,
            0x9E, 0x0F, 0x29, 0x54, 0x9E, 0x10, 0x44, 0x0F,
            0x29, 0x4C, 0x9E, 0x20, 0x48, 0x8B, 0x07, 0x8B,
            0x95, 0x80, 0x02, 0x00, 0x00, 0x4C, 0x8D, 0x44,
            0x24, 0x70, 0x48, 0x8B, 0xCF, 0xFF, 0x50, 0x20
        };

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

        // Fallout4VR.exe 1.2.72.0, raw bytes at 0x142922780..0x1429227B0.
        // This post-t5 packet path selects resource ID 12 when its global
        // renderer predicate is true (ID 1 otherwise), fixes PS slot 3, clears
        // all three auxiliary arguments, and invokes the same guarded staging
        // helper. The first v0.17.14 world run selected ID 1.
        constexpr std::array<std::byte, 49> pixelDepthPacketPathIdentity{
            std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x0D }, std::byte{ 0xB9 }, std::byte{ 0x6B }, std::byte{ 0x91 }, std::byte{ 0x03 }, std::byte{ 0xE8 },
            std::byte{ 0x44 }, std::byte{ 0x20 }, std::byte{ 0x47 }, std::byte{ 0xFF }, std::byte{ 0xB9 }, std::byte{ 0x0C }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0x89 }, std::byte{ 0x74 }, std::byte{ 0x24 }, std::byte{ 0x28 }, std::byte{ 0x84 }, std::byte{ 0xC0 }, std::byte{ 0x8D },
            std::byte{ 0x51 }, std::byte{ 0xF7 }, std::byte{ 0x89 }, std::byte{ 0x74 }, std::byte{ 0x24 }, std::byte{ 0x20 }, std::byte{ 0x44 }, std::byte{ 0x0F },
            std::byte{ 0x45 }, std::byte{ 0xE9 }, std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x4D }, std::byte{ 0xC0 }, std::byte{ 0x45 }, std::byte{ 0x33 },
            std::byte{ 0xC9 }, std::byte{ 0x45 }, std::byte{ 0x8B }, std::byte{ 0xC5 }, std::byte{ 0xE8 }, std::byte{ 0x0F }, std::byte{ 0xD4 }, std::byte{ 0x00 },
            std::byte{ 0x00 }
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
            std::uint8_t viewportScaleLocation{ omittedConstantLocation };
            std::uint8_t splitBlendLocation{ omittedConstantLocation };
            std::uint8_t splitDistanceLocation{ omittedConstantLocation };
            std::uint8_t matrixLocation{ omittedConstantLocation };
            std::uint8_t shadowFilterLocation{ omittedConstantLocation };
            std::uint8_t projectionLocation{ omittedConstantLocation };
            std::uint8_t depthUvScaleLocation{ omittedConstantLocation };
            std::uintptr_t metadata{};
            std::uintptr_t constantGroup{};
            std::uintptr_t staging{};
            std::uint32_t auxiliaryValidMask{};
            std::array<float, auxiliaryFloatCount> splitBlend{};
            std::array<float, auxiliaryFloatCount> splitDistances{};
            std::array<float, shadowProjectionFloatCount> projection{};
            std::array<float, auxiliaryFloatCount> shadowFilter{};
            std::array<float, nativeScaleFloatCount> viewportScale{};
            std::array<float, nativeScaleFloatCount> depthUvScale{};
            std::array<float, originFloatCount> origin{};
            std::array<float, matrixFloatCount> matrices{};
            std::uint32_t matrixFiniteMask{};
            std::uint32_t matrixNonZeroMask{};
            StereoCameraSnapshot reconstructionCamera{};
            DFLightInlineProducerSnapshot producer{};
            std::size_t qualifiedShadowResourceIndex{
                invalidQualifiedShadowResourceIndex
            };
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
            std::uint32_t textureMipLevels{};
            std::uint32_t textureFormat{};
            std::uint32_t textureBindFlags{};
            std::uint32_t textureSampleCount{};
            std::uint32_t viewFormat{};
            std::uint32_t viewDimension{};
            std::uint32_t viewMostDetailedMip{};
            std::uint32_t viewMipLevels{};
            std::uint32_t firstArraySlice{};
            std::uint32_t viewArraySize{};
            bool textureContractValid{};
            bool resourceAlreadyQualified{};
            std::size_t qualifiedResourceIndex{
                static_cast<std::size_t>(-1)
            };
        };

        struct PointerPatchOutcome
        {
            bool owned{};
            bool protectionRestored{};
            bool rolledBack{};
        };

        struct GfsdkDirectionalPassInputs
        {
            bool published{};
            GfsdkViewerDescPair viewers{};
            GfsdkDirectionalPassSource source{};
        };

        std::mutex lifecycleMutex;
        // F4SE message callbacks publish immutable, engine-derived inputs.
        // One-shot diagnostic workers consume copies after the renderer has
        // published DFLight constants. Renderer hooks never take this lock.
        std::mutex gfsdkDirectionalPassInputsMutex;
        GfsdkDirectionalPassInputs stagedGfsdkDirectionalPassInputs;

        struct GfsdkDirectionalProbeInputAssembly
        {
            bool published{};
            GfsdkLightDescAssembly light{};
            GfsdkDirectionalPassAssembly pass{};
        };

        [[nodiscard]] GfsdkDirectionalProbeInputAssembly
            assembleGfsdkDirectionalProbeInputs(
                const DFLightGpuBindingSnapshot::DirectionalLightConstants&
                    directionalConstants,
                GfsdkDirectionalPassInputs directionalPassInputs) noexcept
        {
            GfsdkDirectionalLightSource directionalLightSource{
                .valid = directionalConstants.valid
            };
            for (std::size_t eye = 0;
                 eye < directionalLightSource.eyeDirection.size();
                 ++eye) {
                std::copy_n(
                    directionalConstants.direction[eye].begin(),
                    directionalLightSource.eyeDirection[eye].size(),
                    directionalLightSource.eyeDirection[eye].begin());
            }
            std::copy_n(
                directionalConstants.color.begin(),
                directionalLightSource.color.size(),
                directionalLightSource.color.begin());

            GfsdkDirectionalProbeInputAssembly result{};
            result.light =
                assembleGfsdkDirectionalLightDesc(directionalLightSource);
            result.published = directionalPassInputs.published;
            directionalPassInputs.source.valid =
                directionalPassInputs.published &&
                directionalPassInputs.source.valid &&
                result.light.valid;
            if (result.light.valid) {
                directionalPassInputs.source.fogLight =
                    result.light.descriptor.lightColor;
            }
            result.pass = assembleGfsdkDirectionalPass(
                directionalPassInputs.viewers,
                directionalPassInputs.source);
            return result;
        }

        [[nodiscard]] GfsdkDirectionalProbeInputAssembly
            assembleStagedGfsdkDirectionalProbeInputs(
                const DFLightGpuBindingSnapshot::DirectionalLightConstants&
                    directionalConstants) noexcept
        {
            GfsdkDirectionalPassInputs directionalPassInputs;
            {
                std::scoped_lock lock(gfsdkDirectionalPassInputsMutex);
                directionalPassInputs = stagedGfsdkDirectionalPassInputs;
            }
            return assembleGfsdkDirectionalProbeInputs(
                directionalConstants,
                directionalPassInputs);
        }
        TechniqueSetupFunction originalTechniqueSetup{};
        PacketResourceStageFunction originalPixelResourcePacketStage{};
        void** techniqueSetupCell{};
        std::uintptr_t pixelShadowPacketCallsite{};
        std::uintptr_t pixelDepthPacketCallsite{};
        runtime::ExecutableCallPatch pixelShadowPacketPatch;
        runtime::ExecutableCallPatch pixelDepthPacketPatch;
        std::byte* executableImage{};
        std::size_t executableImageExtent{};
        std::atomic_bool installed{};
        std::atomic_bool identityVerified{};
        std::atomic_bool bindingIdentityVerified{};
        std::atomic_bool depthBindingIdentityVerified{};
        std::atomic_bool protectionRestored{};
        std::atomic_uint64_t invocations{};
        std::atomic_uint64_t directionalInvocations{};
        std::atomic_uint64_t successfulCaptures{};
        std::atomic_uint64_t rejectedCaptures{};
        std::atomic_uint64_t resourcePairingFailures{};
        std::atomic_uint64_t contendedCaptures{};
        std::atomic_uint32_t lastDescriptor{};
        std::atomic_bool firstCaptureReportQueued{};
        std::atomic_bool firstCaptureReportCompleted{};
        std::atomic_uint64_t firstCaptureReportQueueFailures{};
        std::atomic_flag captureWriter = ATOMIC_FLAG_INIT;
        std::atomic_uint64_t captureSequence{};
        std::atomic_uint32_t capturedDescriptor{};
        std::atomic_uint32_t capturedLocations{};
        std::atomic_uint32_t capturedNativeScaleLocations{};
        std::atomic_uintptr_t capturedMetadata{};
        std::atomic_uintptr_t capturedConstantGroup{};
        std::atomic_uintptr_t capturedStaging{};
        std::atomic_uint32_t capturedAuxiliaryValidMask{};
        std::array<std::atomic_uint32_t, auxiliaryFloatCount>
            capturedSplitBlend{};
        std::array<std::atomic_uint32_t, auxiliaryFloatCount>
            capturedSplitDistances{};
        std::array<std::atomic_uint32_t, shadowProjectionFloatCount>
            capturedProjection{};
        std::array<std::atomic_uint32_t, auxiliaryFloatCount>
            capturedShadowFilter{};
        std::array<std::atomic_uint32_t, nativeScaleFloatCount>
            capturedViewportScale{};
        std::array<std::atomic_uint32_t, nativeScaleFloatCount>
            capturedDepthUvScale{};
        std::array<std::atomic_uint32_t, originFloatCount>
            capturedOriginBits{};
        std::array<std::atomic_uint32_t, matrixFloatCount>
            capturedMatrixBits{};
        std::atomic_bool capturedInlineProducerValid{};
        std::atomic_uintptr_t capturedInlineProducerViewProvider{};
        std::atomic_uintptr_t capturedInlineProducerViewDispatch{};
        std::array<std::atomic_uint32_t, 16>
            capturedInlineProducerBaseTransformBits{};
        std::array<std::atomic_uint32_t, originFloatCount>
            capturedInlineProducerSourceVectorBits{};
        std::array<std::atomic_uint32_t, stereoInverseFloatCount>
            capturedReconstructionInverseBits{};
        std::array<std::atomic_uint32_t, stereoPrimaryInverseFloatCount>
            capturedReconstructionPrimaryInverseBits{};
        std::array<std::atomic_uint32_t, stereoOriginFloatCount>
            capturedReconstructionOriginBits{};
        std::array<std::atomic_uint32_t, dFLightEyeCount>
            capturedReconstructionDeterminantBits{};
        std::atomic_uint32_t capturedMatrixFiniteMask{};
        std::atomic_uint32_t capturedMatrixNonZeroMask{};
        std::atomic_size_t capturedQualifiedShadowResourceIndex{
            invalidQualifiedShadowResourceIndex
        };
        std::atomic_uint64_t gpuBindingObservations{};
        std::atomic_uint64_t gpuQualifiedBindingPairs{};
        std::atomic_uint64_t gpuBindingContendedPublications{};
        std::atomic_uint64_t pixelShaderCreationObservations{};
        std::atomic_uint64_t verifiedVrDFLightPixelShaderCreations{};
        std::atomic_uint64_t pixelShaderBindingObservations{};
        std::atomic_uint64_t verifiedVrDFLightPixelShaderBindings{};
        std::atomic_flag gpuBindingWriter = ATOMIC_FLAG_INIT;
        std::atomic_uint64_t gpuBindingSequence{};
        std::atomic_uintptr_t gpuBoundContext{};
        std::atomic_uintptr_t gpuBoundPixelShader{};
        std::atomic_size_t gpuBoundPixelShaderRegistryIndex{
            invalidVerifiedVrDFLightPixelShaderIndex
        };
        std::atomic_size_t gpuBoundPixelShaderBytecodeLength{};
        std::array<std::atomic_uint32_t, 4>
            gpuBoundPixelShaderChecksumWords{};
        std::atomic_bool gpuBoundPixelShaderVerified{};
        std::atomic_flag directionalLightCaptureWriter = ATOMIC_FLAG_INIT;
        std::atomic<DirectionalLightCapturePhase>
            directionalLightCapturePhase{ DirectionalLightCapturePhase::idle };
        std::atomic_uint64_t directionalLightCaptureAttempts{};
        std::atomic_uint64_t directionalLightPendingMaps{};
        std::atomic_uint32_t directionalLightCaptureResult{};
        std::atomic_bool directionalLightCaptureValid{};
        std::array<std::atomic_uint32_t,
            directionalLightCapturedFloatCount>
            capturedDirectionalLightBits{};
        Microsoft::WRL::ComPtr<ID3D11DeviceContext>
            directionalLightCaptureContext;
        Microsoft::WRL::ComPtr<ID3D11Buffer>
            directionalLightCaptureStagingBuffer;
        std::atomic_uintptr_t gpuBoundDepthView{};
        std::atomic_uintptr_t gpuBoundShadowView{};
        std::atomic_size_t gpuBoundDepthResourceIndex{
            invalidQualifiedDepthResourceIndex
        };
        std::atomic_size_t gpuBoundShadowResourceIndex{
            invalidQualifiedShadowResourceIndex
        };
        std::atomic_size_t gpuBoundComparisonSamplerIndex{
            invalidQualifiedComparisonSamplerIndex
        };
        std::atomic_size_t gpuBoundNativeDFLightConstantBufferIndex{
            invalidQualifiedNativeConstantBufferIndex
        };
        std::atomic_size_t gpuBoundNativeStereoConstantBufferIndex{
            invalidQualifiedNativeConstantBufferIndex
        };
        std::atomic_size_t gpuBoundNativeCameraConstantBufferIndex{
            invalidQualifiedNativeConstantBufferIndex
        };
        // The native buffers use D3D11_MAP_WRITE_DISCARD and can be renamed
        // after the verified draw. These process-lifetime default buffers own
        // command-stream copies of the exact completed draw state.
        std::atomic_flag gpuConstantSnapshotWriter = ATOMIC_FLAG_INIT;
        Microsoft::WRL::ComPtr<ID3D11Buffer>
            gpuDFLightConstantSnapshotOwner;
        Microsoft::WRL::ComPtr<ID3D11Buffer>
            gpuStereoConstantSnapshotOwner;
        Microsoft::WRL::ComPtr<ID3D11Buffer>
            gpuCameraConstantSnapshotOwner;
        std::atomic<ID3D11Buffer*> gpuDFLightConstantSnapshot{};
        std::atomic<ID3D11Buffer*> gpuStereoConstantSnapshot{};
        std::atomic<ID3D11Buffer*> gpuCameraConstantSnapshot{};
        std::atomic_uint64_t gpuConstantSnapshotBindingId{};
        std::atomic_uint64_t gpuConstantSnapshotCopies{};
        std::atomic_uint64_t gpuConstantSnapshotFailures{};
        std::atomic_uint64_t gpuConstantSnapshotContentions{};
        std::atomic_bool firstGpuBindingReportQueued{};
        std::atomic_bool firstGpuBindingReportCompleted{};
        std::atomic_uint64_t firstGpuBindingReportQueueFailures{};
        std::atomic_uintptr_t firstGpuBoundPixelShader{};
        std::atomic_size_t firstGpuBoundPixelShaderRegistryIndex{
            invalidVerifiedVrDFLightPixelShaderIndex
        };
        std::atomic_size_t firstGpuBoundPixelShaderBytecodeLength{};
        std::array<std::atomic_uint32_t, 4>
            firstGpuBoundPixelShaderChecksumWords{};
        std::atomic_bool firstGpuBoundPixelShaderVerified{};

        std::array<Microsoft::WRL::ComPtr<ID3D11SamplerState>,
            maximumQualifiedComparisonSamplers>
            qualifiedComparisonSamplerOwners;
        std::array<D3D11_SAMPLER_DESC, maximumQualifiedComparisonSamplers>
            qualifiedComparisonSamplerDescriptions{};
        std::atomic_size_t qualifiedComparisonSamplerCount{};
        std::atomic_flag qualifiedComparisonSamplerWriter = ATOMIC_FLAG_INIT;
        std::atomic_uint64_t packetShadowBindingSequence{};
        std::atomic_uintptr_t packetShadowBindingContext{};
        std::atomic_size_t packetShadowBindingResourceIndex{
            invalidQualifiedShadowResourceIndex
        };
        std::atomic_size_t packetShadowBindingSamplerIndex{
            invalidQualifiedComparisonSamplerIndex
        };
        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>,
            maximumQualifiedNativeConstantBuffers>
            qualifiedNativeDFLightConstantBufferOwners;
        std::array<D3D11_BUFFER_DESC,
            maximumQualifiedNativeConstantBuffers>
            qualifiedNativeDFLightConstantBufferDescriptions{};
        std::atomic_size_t qualifiedNativeDFLightConstantBufferCount{};
        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>,
            maximumQualifiedNativeConstantBuffers>
            qualifiedNativeStereoConstantBufferOwners;
        std::array<D3D11_BUFFER_DESC,
            maximumQualifiedNativeConstantBuffers>
            qualifiedNativeStereoConstantBufferDescriptions{};
        std::atomic_size_t qualifiedNativeStereoConstantBufferCount{};
        std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>,
            maximumQualifiedNativeConstantBuffers>
            qualifiedNativeCameraConstantBufferOwners;
        std::array<D3D11_BUFFER_DESC,
            maximumQualifiedNativeConstantBuffers>
            qualifiedNativeCameraConstantBufferDescriptions{};
        std::atomic_size_t qualifiedNativeCameraConstantBufferCount{};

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
        std::atomic_uintptr_t activeShadowResourceEntry{};
        std::atomic_flag qualifiedShadowResourceWriter = ATOMIC_FLAG_INIT;

        std::atomic_uint64_t depthBindingCallInvocations{};
        std::atomic_uint64_t depthBindingCaptureAttempts{};
        std::atomic_uint64_t successfulDepthBindingCaptures{};
        std::atomic_uint64_t rejectedDepthBindingCaptures{};
        std::atomic_bool firstDepthBindingReportQueued{};
        std::atomic_bool firstDepthBindingReportCompleted{};
        std::atomic_uint64_t firstDepthBindingReportQueueFailures{};
        std::atomic_flag depthBindingCaptureWriter = ATOMIC_FLAG_INIT;
        std::atomic_uint64_t depthBindingCaptureSequence{};
        std::atomic_uint32_t capturedDepthBindingFailureStage{};
        std::atomic_uintptr_t capturedDepthPacketBuilder{};
        std::atomic_uint32_t capturedDepthBindingSlot{};
        std::atomic_int32_t capturedDepthResourceId{ -1 };
        std::atomic_int32_t capturedDepthAuxiliary0{};
        std::atomic_int32_t capturedDepthAuxiliary1{};
        std::atomic_int32_t capturedDepthAuxiliary2{};
        std::atomic_int32_t capturedDepthRemappedResourceIndex{ -1 };
        std::atomic_uintptr_t capturedDepthResolvedResourceEntry{};
        std::atomic_uintptr_t capturedDepthPacketResourceEntry{};
        std::atomic_bool capturedDepthPacketEntryMatches{};
        std::atomic_uintptr_t capturedDepthResolvedShaderResourceView{};
        std::atomic_uintptr_t capturedDepthTextureIdentity{};
        std::atomic_uint32_t capturedDepthTextureWidth{};
        std::atomic_uint32_t capturedDepthTextureHeight{};
        std::atomic_uint32_t capturedDepthTextureArraySize{};
        std::atomic_uint32_t capturedDepthTextureMipLevels{};
        std::atomic_uint32_t capturedDepthTextureFormat{};
        std::atomic_uint32_t capturedDepthTextureBindFlags{};
        std::atomic_uint32_t capturedDepthTextureSampleCount{};
        std::atomic_uint32_t capturedDepthViewFormat{};
        std::atomic_uint32_t capturedDepthViewDimension{};
        std::atomic_uint32_t capturedDepthViewMostDetailedMip{};
        std::atomic_uint32_t capturedDepthViewMipLevels{};
        std::atomic_bool capturedDepthTextureContractValid{};
        std::array<Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>,
            maximumQualifiedDepthResources> qualifiedDepthResourceOwners;
        std::atomic_size_t qualifiedDepthResourceCount{};
        std::atomic_size_t currentQualifiedDepthResourceIndex{
            invalidQualifiedDepthResourceIndex
        };
        std::atomic_uintptr_t activeDepthResourceEntry{};
        std::atomic_flag qualifiedDepthResourceWriter = ATOMIC_FLAG_INIT;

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
        void __fastcall hookPixelDepthPacketStage(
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

        DWORD WINAPI reportFirstDepthBindingCapture(void*) noexcept
        {
            firstDepthBindingReportCompleted.store(
                true,
                std::memory_order_release);
            logDFLightShadowDiagnosticSnapshot("FirstDepthBindingWorker");
            return 0;
        }

        void queueFirstDepthBindingCaptureReport() noexcept
        {
            bool expected = false;
            if (!firstDepthBindingReportQueued.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel,
                    std::memory_order_relaxed)) {
                return;
            }
            if (!QueueUserWorkItem(
                    reportFirstDepthBindingCapture,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                firstDepthBindingReportQueueFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                firstDepthBindingReportQueued.store(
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

        [[nodiscard]] bool captureInlineProducerInputs(
            const void* pass,
            const void* techniqueState,
            std::uint32_t descriptor,
            DFLightInlineProducerSnapshot& output) noexcept
        {
            output = {};
            if ((descriptor & alternateInlineProducerDescriptorMask) == 0) {
                return false;
            }
            std::uintptr_t shadowContextHandle{};
            std::uintptr_t viewOwner{};
            std::uintptr_t viewProviderVtable{};
            if (!readValue(
                    pass,
                    passShadowContextHandleOffset,
                    shadowContextHandle) ||
                !readValue(
                    reinterpret_cast<const void*>(shadowContextHandle),
                    inlineProducerViewOwnerOffset,
                    viewOwner) ||
                !readValue(
                    reinterpret_cast<const void*>(viewOwner),
                    inlineProducerViewProviderOffset,
                    output.viewProvider) ||
                !readValue(
                    reinterpret_cast<const void*>(output.viewProvider),
                    0,
                    viewProviderVtable) ||
                !readValue(
                    reinterpret_cast<const void*>(viewProviderVtable),
                    inlineProducerViewDispatchOffset,
                    output.viewTransformDispatch) ||
                !readValue(
                    techniqueState,
                    inlineProducerBaseTransformOffset,
                    output.baseTransform) ||
                !isExecutableRange(
                    reinterpret_cast<const void*>(
                        output.viewTransformDispatch),
                    1)) {
                return false;
            }
            for (std::size_t eye = 0;
                 eye < output.sourceVectors.size();
                 ++eye) {
                if (!readValue(
                        techniqueState,
                        techniqueOriginOffset +
                            eye * inlineProducerSourceVectorStride,
                        output.sourceVectors[eye])) {
                    return false;
                }
            }

            const auto finiteValues = [](const auto& values) {
                return std::all_of(
                    values.begin(),
                    values.end(),
                    [](float value) {
                        return std::isfinite(value);
                    });
            };
            output.valid = finiteValues(output.baseTransform) &&
                std::all_of(
                    output.sourceVectors.begin(),
                    output.sourceVectors.end(),
                    finiteValues);
            return output.valid;
        }

        void publishInlineProducerInputs(
            const DFLightInlineProducerSnapshot& input) noexcept
        {
            capturedInlineProducerValid.store(
                input.valid,
                std::memory_order_relaxed);
            capturedInlineProducerViewProvider.store(
                input.viewProvider,
                std::memory_order_relaxed);
            capturedInlineProducerViewDispatch.store(
                input.viewTransformDispatch,
                std::memory_order_relaxed);
            for (std::size_t component = 0;
                 component < input.baseTransform.size();
                 ++component) {
                capturedInlineProducerBaseTransformBits[component].store(
                    std::bit_cast<std::uint32_t>(
                        input.baseTransform[component]),
                    std::memory_order_relaxed);
            }
            for (std::size_t eye = 0;
                 eye < input.sourceVectors.size();
                 ++eye) {
                for (std::size_t component = 0;
                     component < input.sourceVectors[eye].size();
                     ++component) {
                    const auto index = eye * 3 + component;
                    capturedInlineProducerSourceVectorBits[index].store(
                        std::bit_cast<std::uint32_t>(
                            input.sourceVectors[eye][component]),
                        std::memory_order_relaxed);
                }
            }
        }

        void readPublishedInlineProducerInputs(
            DFLightInlineProducerSnapshot& output) noexcept
        {
            output.valid = capturedInlineProducerValid.load(
                std::memory_order_relaxed);
            output.viewProvider =
                capturedInlineProducerViewProvider.load(
                    std::memory_order_relaxed);
            output.viewTransformDispatch =
                capturedInlineProducerViewDispatch.load(
                    std::memory_order_relaxed);
            for (std::size_t component = 0;
                 component < output.baseTransform.size();
                 ++component) {
                output.baseTransform[component] = std::bit_cast<float>(
                    capturedInlineProducerBaseTransformBits[component].load(
                        std::memory_order_relaxed));
            }
            for (std::size_t eye = 0;
                 eye < output.sourceVectors.size();
                 ++eye) {
                for (std::size_t component = 0;
                     component < output.sourceVectors[eye].size();
                     ++component) {
                    const auto index = eye * 3 + component;
                    output.sourceVectors[eye][component] =
                        std::bit_cast<float>(
                            capturedInlineProducerSourceVectorBits[index].load(
                                std::memory_order_relaxed));
                }
            }
        }

        [[nodiscard]] bool validNativeScale(
            const std::array<float, nativeScaleFloatCount>& scale) noexcept
        {
            for (const auto value : scale) {
                if (!std::isfinite(value) || value <= 0.0f ||
                    value > maximumNativeScale) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool validNativeShadowFilter(
            const CapturePayload& payload) noexcept
        {
            const auto splitNear = payload.splitBlend[0];
            const auto splitFar = payload.splitBlend[1];
            const auto texelScale = payload.shadowFilter[2];
            if (!std::isfinite(splitNear) || !std::isfinite(splitFar) ||
                splitNear < 0.0f || splitFar > 1.0f ||
                splitNear >= splitFar || !std::isfinite(texelScale) ||
                texelScale <= 0.0f ||
                texelScale > maximumShadowTexelScale) {
                return false;
            }

            for (std::size_t cascade = 0;
                 cascade < activeShadowCascadeCount;
                 ++cascade) {
                const auto depthMinimum = payload.projection[cascade * 4 + 2];
                const auto depthMaximum = payload.projection[cascade * 4 + 3];
                if (!std::isfinite(depthMinimum) ||
                    !std::isfinite(depthMaximum) ||
                    depthMinimum >= depthMaximum) {
                    return false;
                }
            }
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

        [[nodiscard]] bool ownsPixelDepthPacketCall() noexcept
        {
            return pixelDepthPacketPatch.ownsCode();
        }

        [[nodiscard]] bool selectQualifiedShadowResource(
            ID3D11ShaderResourceView* resource,
            std::size_t& selectedIndex) noexcept
        {
            selectedIndex = invalidQualifiedShadowResourceIndex;
            if (!resource) {
                return false;
            }

            const auto count = qualifiedShadowResourceCount.load(
                std::memory_order_acquire);
            for (std::size_t index = 0; index < count; ++index) {
                if (qualifiedShadowResourceOwners[index].Get() == resource) {
                    selectedIndex = index;
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] bool retainQualifiedShadowResource(
            ID3D11ShaderResourceView* resource,
            std::size_t& retainedIndex) noexcept
        {
            if (selectQualifiedShadowResource(resource, retainedIndex)) {
                currentQualifiedShadowResourceIndex.store(
                    retainedIndex,
                    std::memory_order_release);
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
                    retainedIndex = index;
                    retained = true;
                    break;
                }
            }
            if (!retained && count < maximumQualifiedShadowResources) {
                qualifiedShadowResourceOwners[count] = resource;
                qualifiedShadowResourceCount.store(
                    count + 1,
                    std::memory_order_release);
                retainedIndex = count;
                retained = true;
            }
            if (retained) {
                currentQualifiedShadowResourceIndex.store(
                    retainedIndex,
                    std::memory_order_release);
            }
            qualifiedShadowResourceWriter.clear(std::memory_order_release);
            return retained;
        }

        [[nodiscard]] bool selectQualifiedDepthResource(
            ID3D11ShaderResourceView* resource,
            std::size_t& selectedIndex) noexcept
        {
            selectedIndex = invalidQualifiedDepthResourceIndex;
            if (!resource) {
                return false;
            }
            const auto count = qualifiedDepthResourceCount.load(
                std::memory_order_acquire);
            for (std::size_t index = 0; index < count; ++index) {
                if (qualifiedDepthResourceOwners[index].Get() == resource) {
                    selectedIndex = index;
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] bool retainQualifiedDepthResource(
            ID3D11ShaderResourceView* resource,
            std::size_t& retainedIndex) noexcept
        {
            if (selectQualifiedDepthResource(resource, retainedIndex)) {
                currentQualifiedDepthResourceIndex.store(
                    retainedIndex,
                    std::memory_order_release);
                return true;
            }
            if (qualifiedDepthResourceWriter.test_and_set(
                    std::memory_order_acquire)) {
                return false;
            }

            bool retained = false;
            auto count = qualifiedDepthResourceCount.load(
                std::memory_order_relaxed);
            for (std::size_t index = 0; index < count; ++index) {
                if (qualifiedDepthResourceOwners[index].Get() == resource) {
                    retainedIndex = index;
                    retained = true;
                    break;
                }
            }
            if (!retained && count < maximumQualifiedDepthResources) {
                qualifiedDepthResourceOwners[count] = resource;
                qualifiedDepthResourceCount.store(
                    count + 1,
                    std::memory_order_release);
                retainedIndex = count;
                retained = true;
            }
            if (retained) {
                currentQualifiedDepthResourceIndex.store(
                    retainedIndex,
                    std::memory_order_release);
            }
            qualifiedDepthResourceWriter.clear(std::memory_order_release);
            return retained;
        }

        [[nodiscard]] bool validComparisonSamplerDescription(
            const D3D11_SAMPLER_DESC& description) noexcept
        {
            return D3D11_DECODE_IS_COMPARISON_FILTER(description.Filter) != 0 &&
                description.ComparisonFunc >= D3D11_COMPARISON_NEVER &&
                description.ComparisonFunc <= D3D11_COMPARISON_ALWAYS &&
                std::isfinite(description.MipLODBias) &&
                std::isfinite(description.MinLOD) &&
                std::isfinite(description.MaxLOD) &&
                description.MinLOD <= description.MaxLOD;
        }

        [[nodiscard]] bool selectQualifiedComparisonSampler(
            ID3D11SamplerState* sampler,
            std::size_t& selectedIndex) noexcept
        {
            selectedIndex = invalidQualifiedComparisonSamplerIndex;
            if (!sampler) {
                return false;
            }

            const auto count = qualifiedComparisonSamplerCount.load(
                std::memory_order_acquire);
            for (std::size_t index = 0; index < count; ++index) {
                if (qualifiedComparisonSamplerOwners[index].Get() == sampler) {
                    selectedIndex = index;
                    return true;
                }
            }
            return false;
        }

        [[nodiscard]] bool retainQualifiedComparisonSampler(
            ID3D11SamplerState* sampler,
            const D3D11_SAMPLER_DESC& description,
            std::size_t& retainedIndex) noexcept
        {
            if (!validComparisonSamplerDescription(description)) {
                return false;
            }
            if (selectQualifiedComparisonSampler(sampler, retainedIndex)) {
                return true;
            }
            if (qualifiedComparisonSamplerWriter.test_and_set(
                    std::memory_order_acquire)) {
                return false;
            }

            bool retained = false;
            auto count = qualifiedComparisonSamplerCount.load(
                std::memory_order_relaxed);
            for (std::size_t index = 0; index < count; ++index) {
                if (qualifiedComparisonSamplerOwners[index].Get() == sampler) {
                    retainedIndex = index;
                    retained = true;
                    break;
                }
            }
            if (!retained && count < maximumQualifiedComparisonSamplers) {
                qualifiedComparisonSamplerOwners[count] = sampler;
                qualifiedComparisonSamplerDescriptions[count] = description;
                qualifiedComparisonSamplerCount.store(
                    count + 1,
                    std::memory_order_release);
                retainedIndex = count;
                retained = true;
            }
            qualifiedComparisonSamplerWriter.clear(std::memory_order_release);
            return retained;
        }

        [[nodiscard]] bool validNativeConstantBufferDescription(
            const D3D11_BUFFER_DESC& description,
            std::uint32_t minimumByteWidth) noexcept
        {
            return (description.BindFlags & D3D11_BIND_CONSTANT_BUFFER) != 0 &&
                description.ByteWidth >= minimumByteWidth &&
                (description.ByteWidth % 16u) == 0;
        }

        template <std::size_t Capacity>
        [[nodiscard]] bool retainQualifiedNativeConstantBuffer(
            ID3D11Buffer* buffer,
            const D3D11_BUFFER_DESC& description,
            std::array<Microsoft::WRL::ComPtr<ID3D11Buffer>, Capacity>& owners,
            std::array<D3D11_BUFFER_DESC, Capacity>& descriptions,
            std::atomic_size_t& publishedCount,
            std::size_t& retainedIndex) noexcept
        {
            retainedIndex = Capacity;
            if (!buffer) {
                return false;
            }

            auto count = publishedCount.load(std::memory_order_acquire);
            for (std::size_t index = 0; index < count; ++index) {
                if (owners[index].Get() == buffer) {
                    retainedIndex = index;
                    return true;
                }
            }
            if (count >= Capacity) {
                return false;
            }

            // The GPU-binding publication flag serializes this bounded,
            // process-lifetime owner registry. Publish the count only after
            // the owning COM reference and immutable description are ready.
            owners[count] = buffer;
            descriptions[count] = description;
            publishedCount.store(count + 1, std::memory_order_release);
            retainedIndex = count;
            return true;
        }

        [[nodiscard]] BindingCaptureFailure inspectTextureResource(
            ID3D11ShaderResourceView* shaderResourceView,
            BindingCapturePayload& payload) noexcept
        {
            payload.resolvedShaderResourceView =
                reinterpret_cast<std::uintptr_t>(shaderResourceView);
            if (!shaderResourceView) {
                return BindingCaptureFailure::resolvedShaderResourceView;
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
            payload.textureMipLevels = textureDescription.MipLevels;
            payload.textureFormat = textureDescription.Format;
            payload.textureBindFlags = textureDescription.BindFlags;
            payload.textureSampleCount = textureDescription.SampleDesc.Count;
            payload.viewFormat = viewDescription.Format;
            payload.viewDimension = viewDescription.ViewDimension;
            if (viewDescription.ViewDimension == D3D11_SRV_DIMENSION_TEXTURE2D) {
                payload.viewMostDetailedMip =
                    viewDescription.Texture2D.MostDetailedMip;
                payload.viewMipLevels = viewDescription.Texture2D.MipLevels;
            } else if (viewDescription.ViewDimension ==
                D3D11_SRV_DIMENSION_TEXTURE2DARRAY) {
                payload.viewMostDetailedMip =
                    viewDescription.Texture2DArray.MostDetailedMip;
                payload.viewMipLevels =
                    viewDescription.Texture2DArray.MipLevels;
                payload.firstArraySlice =
                    viewDescription.Texture2DArray.FirstArraySlice;
                payload.viewArraySize =
                    viewDescription.Texture2DArray.ArraySize;
            }
            return BindingCaptureFailure::none;
        }

        [[nodiscard]] BindingCaptureFailure qualifyShadowResource(
            ID3D11ShaderResourceView* shaderResourceView,
            BindingCapturePayload& payload,
            std::size_t& qualifiedIndex) noexcept
        {
            payload.resolvedShaderResourceView =
                reinterpret_cast<std::uintptr_t>(shaderResourceView);
            if (selectQualifiedShadowResource(
                    shaderResourceView,
                    qualifiedIndex)) {
                payload.textureContractValid = true;
                payload.resourceAlreadyQualified = true;
                payload.qualifiedResourceIndex = qualifiedIndex;
                return BindingCaptureFailure::none;
            }
            const auto inspection = inspectTextureResource(
                shaderResourceView,
                payload);
            if (inspection != BindingCaptureFailure::none) {
                return inspection;
            }
            constexpr std::uint32_t requiredBindFlags =
                D3D11_BIND_DEPTH_STENCIL | D3D11_BIND_SHADER_RESOURCE;
            payload.textureContractValid =
                payload.textureWidth == expectedShadowWidth &&
                payload.textureHeight == expectedShadowHeight &&
                payload.textureArraySize >= minimumShadowArraySize &&
                payload.textureArraySize <= maximumShadowArraySize &&
                payload.textureMipLevels == 1 &&
                payload.textureFormat == DXGI_FORMAT_R16_TYPELESS &&
                (payload.textureBindFlags & requiredBindFlags) ==
                    requiredBindFlags &&
                payload.textureSampleCount == 1 &&
                payload.viewFormat == DXGI_FORMAT_R16_UNORM &&
                payload.viewDimension ==
                    D3D11_SRV_DIMENSION_TEXTURE2DARRAY &&
                payload.viewMostDetailedMip == 0 &&
                payload.viewMipLevels == 1 &&
                payload.firstArraySlice == 0 &&
                payload.viewArraySize == payload.textureArraySize;
            if (!payload.textureContractValid) {
                return BindingCaptureFailure::textureContract;
            }
            if (!retainQualifiedShadowResource(
                    shaderResourceView,
                    qualifiedIndex)) {
                return BindingCaptureFailure::qualifiedResourceRetention;
            }
            payload.qualifiedResourceIndex = qualifiedIndex;
            return BindingCaptureFailure::none;
        }

        [[nodiscard]] bool isFloatDepthViewFormat(
            std::uint32_t format) noexcept
        {
            switch (static_cast<DXGI_FORMAT>(format)) {
            case DXGI_FORMAT_R16_FLOAT:
            case DXGI_FORMAT_R16_UNORM:
            case DXGI_FORMAT_R24_UNORM_X8_TYPELESS:
            case DXGI_FORMAT_R32_FLOAT:
            case DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS:
                return true;
            default:
                return false;
            }
        }

        [[nodiscard]] BindingCaptureFailure qualifyDepthResource(
            ID3D11ShaderResourceView* shaderResourceView,
            BindingCapturePayload& payload,
            std::size_t& qualifiedIndex) noexcept
        {
            payload.resolvedShaderResourceView =
                reinterpret_cast<std::uintptr_t>(shaderResourceView);
            if (selectQualifiedDepthResource(
                    shaderResourceView,
                    qualifiedIndex)) {
                payload.textureContractValid = true;
                payload.resourceAlreadyQualified = true;
                payload.qualifiedResourceIndex = qualifiedIndex;
                return BindingCaptureFailure::none;
            }
            const auto inspection = inspectTextureResource(
                shaderResourceView,
                payload);
            if (inspection != BindingCaptureFailure::none) {
                return inspection;
            }
            payload.textureContractValid =
                payload.textureWidth > 0 &&
                payload.textureWidth <= D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION &&
                payload.textureHeight > 0 &&
                payload.textureHeight <= D3D11_REQ_TEXTURE2D_U_OR_V_DIMENSION &&
                payload.textureArraySize == 1 &&
                payload.textureMipLevels >= 1 &&
                (payload.textureBindFlags & D3D11_BIND_SHADER_RESOURCE) != 0 &&
                payload.textureSampleCount == 1 &&
                payload.viewDimension == D3D11_SRV_DIMENSION_TEXTURE2D &&
                payload.viewMostDetailedMip < payload.textureMipLevels &&
                payload.viewMipLevels >= 1 &&
                isFloatDepthViewFormat(payload.viewFormat);
            if (!payload.textureContractValid) {
                return BindingCaptureFailure::textureContract;
            }
            if (!retainQualifiedDepthResource(
                    shaderResourceView,
                    qualifiedIndex)) {
                return BindingCaptureFailure::qualifiedResourceRetention;
            }
            payload.qualifiedResourceIndex = qualifiedIndex;
            return BindingCaptureFailure::none;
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
            return (payload.matrixFiniteMask & activeCascadeMatrixMask) ==
                    activeCascadeMatrixMask &&
                (payload.matrixNonZeroMask & activeCascadeMatrixMask) ==
                    activeCascadeMatrixMask;
        }

        [[nodiscard]] bool buildCapture(
            void* compiledProgram,
            void* techniqueState,
            std::uint32_t descriptor,
            const DFLightInlineProducerSnapshot& producer,
            CapturePayload& payload) noexcept
        {
            payload.descriptor = descriptor;
            payload.producer = producer;
            if (!readValue(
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
                    viewportScaleMetadataOffset,
                    payload.viewportScaleLocation) ||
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
                    shadowFilterMetadataOffset,
                    payload.shadowFilterLocation) ||
                !readValue(
                    reinterpret_cast<const void*>(payload.metadata),
                    projectionMetadataOffset,
                    payload.projectionLocation) ||
                !readValue(
                    reinterpret_cast<const void*>(payload.metadata),
                    depthUvScaleMetadataOffset,
                    payload.depthUvScaleLocation) ||
                !readValue(
                    techniqueState,
                    techniqueOriginOffset,
                    payload.origin) ||
                !readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.matrixLocation,
                    payload.matrices.data(),
                    payload.matrices.size()) ||
                !readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.viewportScaleLocation,
                    payload.viewportScale.data(),
                    payload.viewportScale.size()) ||
                !readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.depthUvScaleLocation,
                    payload.depthUvScale.data(),
                    payload.depthUvScale.size()) ||
                !readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.splitBlendLocation,
                    payload.splitBlend.data(),
                    payload.splitBlend.size()) ||
                !readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.shadowFilterLocation,
                    payload.shadowFilter.data(),
                    payload.shadowFilter.size()) ||
                !readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.projectionLocation,
                    payload.projection.data(),
                    payload.projection.size()) ||
                !validNativeScale(payload.viewportScale) ||
                !validNativeScale(payload.depthUvScale) ||
                !validNativeShadowFilter(payload)) {
                return false;
            }
            for (const auto value : payload.origin) {
                if (!std::isfinite(value) ||
                    std::abs(value) > maximumOriginMagnitude) {
                    return false;
                }
            }
            payload.auxiliaryValidMask |=
                (1u << 0) | (1u << 2) | (1u << 3) | (1u << 4) |
                (1u << 5);

            if (readConstantBlock(
                    reinterpret_cast<const void*>(payload.staging),
                    payload.splitDistanceLocation,
                    payload.splitDistances.data(),
                    payload.splitDistances.size())) {
                payload.auxiliaryValidMask |= 1u << 1;
            }
            if (!captureMatrixValidity(payload)) {
                return false;
            }

            // Raw FO4VR packet construction stores the address of the global
            // resource-table entry, not the SRV value in that entry. Packet
            // setup is normally one-time while the entry rotates among live
            // shadow arrays. Resolve and retain its current SRV alongside each
            // live matrix capture so the consumer receives a coherent pair.
            const auto resourceEntry = activeShadowResourceEntry.load(
                std::memory_order_acquire);
            std::uintptr_t currentShaderResourceView{};
            if (resourceEntry == 0 ||
                !readValue(
                    reinterpret_cast<const void*>(resourceEntry),
                    0,
                    currentShaderResourceView) ||
                currentShaderResourceView == 0) {
                resourcePairingFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return false;
            }

            BindingCapturePayload resourcePayload;
            std::size_t qualifiedIndex{ invalidQualifiedShadowResourceIndex };
            const auto qualification = qualifyShadowResource(
                reinterpret_cast<ID3D11ShaderResourceView*>(
                    currentShaderResourceView),
                resourcePayload,
                qualifiedIndex);
            payload.reconstructionCamera = captureStereoCameraSnapshot();
            std::uintptr_t confirmedShaderResourceView{};
            if (qualification != BindingCaptureFailure::none ||
                !payload.reconstructionCamera.valid ||
                !readValue(
                    reinterpret_cast<const void*>(resourceEntry),
                    0,
                    confirmedShaderResourceView) ||
                confirmedShaderResourceView != currentShaderResourceView) {
                resourcePairingFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return false;
            }
            payload.qualifiedShadowResourceIndex = qualifiedIndex;
            return true;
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
            const auto nativeScaleLocations =
                static_cast<std::uint32_t>(payload.viewportScaleLocation) |
                (static_cast<std::uint32_t>(
                     payload.depthUvScaleLocation)
                 << 8) |
                (static_cast<std::uint32_t>(payload.shadowFilterLocation) << 16);
            capturedNativeScaleLocations.store(
                nativeScaleLocations,
                std::memory_order_relaxed);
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
                capturedShadowFilter[index].store(
                    std::bit_cast<std::uint32_t>(payload.shadowFilter[index]),
                    std::memory_order_relaxed);
            }
            for (std::size_t index = 0;
                 index < shadowProjectionFloatCount;
                 ++index) {
                capturedProjection[index].store(
                    std::bit_cast<std::uint32_t>(payload.projection[index]),
                    std::memory_order_relaxed);
            }
            for (std::size_t index = 0;
                 index < nativeScaleFloatCount;
                 ++index) {
                capturedViewportScale[index].store(
                    std::bit_cast<std::uint32_t>(
                        payload.viewportScale[index]),
                    std::memory_order_relaxed);
                capturedDepthUvScale[index].store(
                    std::bit_cast<std::uint32_t>(
                        payload.depthUvScale[index]),
                    std::memory_order_relaxed);
            }
            for (std::size_t index = 0; index < originFloatCount; ++index) {
                capturedOriginBits[index].store(
                    std::bit_cast<std::uint32_t>(payload.origin[index]),
                    std::memory_order_relaxed);
            }
            for (std::size_t index = 0; index < matrixFloatCount; ++index) {
                capturedMatrixBits[index].store(
                    std::bit_cast<std::uint32_t>(payload.matrices[index]),
                    std::memory_order_relaxed);
            }
            publishInlineProducerInputs(payload.producer);
            for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                for (std::size_t component = 0; component < 16; ++component) {
                    const auto index = eye * 16 + component;
                    capturedReconstructionInverseBits[index].store(
                        std::bit_cast<std::uint32_t>(
                            payload.reconstructionCamera
                                .inverseComposite[eye][component]),
                        std::memory_order_relaxed);
                }
                for (std::size_t component = 0; component < 4; ++component) {
                    const auto index = eye * 4 + component;
                    capturedReconstructionOriginBits[index].store(
                        std::bit_cast<std::uint32_t>(
                            payload.reconstructionCamera.origin[eye][component]),
                        std::memory_order_relaxed);
                }
                capturedReconstructionDeterminantBits[eye].store(
                    std::bit_cast<std::uint32_t>(
                        payload.reconstructionCamera.determinant[eye]),
                    std::memory_order_relaxed);
            }
            for (std::size_t component = 0;
                 component < stereoPrimaryInverseFloatCount;
                 ++component) {
                capturedReconstructionPrimaryInverseBits[component].store(
                    std::bit_cast<std::uint32_t>(
                        payload.reconstructionCamera.inversePrimary[component]),
                    std::memory_order_relaxed);
            }
            capturedMatrixFiniteMask.store(
                payload.matrixFiniteMask,
                std::memory_order_relaxed);
            capturedMatrixNonZeroMask.store(
                payload.matrixNonZeroMask,
                std::memory_order_relaxed);
            capturedQualifiedShadowResourceIndex.store(
                payload.qualifiedShadowResourceIndex,
                std::memory_order_relaxed);
            captureSequence.fetch_add(1, std::memory_order_release);
            successfulCaptures.fetch_add(1, std::memory_order_release);
            captureWriter.clear(std::memory_order_release);
            queueFirstCaptureReport();
        }

        void captureDirectionalConstants(
            void* compiledProgram,
            void* techniqueState,
            bool descriptorReadable,
            std::uint32_t descriptor,
            const DFLightInlineProducerSnapshot& producer) noexcept
        {
            if (!descriptorReadable) {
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
            if (!buildCapture(
                    compiledProgram,
                    techniqueState,
                    descriptor,
                    producer,
                    payload)) {
                rejectedCaptures.fetch_add(1, std::memory_order_relaxed);
                return;
            }
            publishCapture(payload);
        }

        [[nodiscard]] BindingCaptureFailure resolveBindingCapture(
            void* packetBuilder,
            std::uint32_t slot,
            std::int32_t resourceId,
            std::int32_t auxiliary0,
            std::int32_t auxiliary1,
            std::int32_t auxiliary2,
            std::uint32_t expectedSlot,
            std::int32_t expectedAuxiliary0,
            std::int32_t expectedAuxiliary1,
            std::int32_t expectedAuxiliary2,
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
            if (slot != expectedSlot) {
                return BindingCaptureFailure::bindingSlot;
            }
            if (auxiliary0 != expectedAuxiliary0 ||
                auxiliary1 != expectedAuxiliary1 ||
                auxiliary2 != expectedAuxiliary2) {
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

            return BindingCaptureFailure::none;
        }

        [[nodiscard]] BindingCaptureFailure buildShadowBindingCapture(
            void* packetBuilder,
            std::uint32_t slot,
            std::int32_t resourceId,
            std::int32_t auxiliary0,
            std::int32_t auxiliary1,
            std::int32_t auxiliary2,
            BindingCapturePayload& payload) noexcept
        {
            const auto resolution = resolveBindingCapture(
                packetBuilder,
                slot,
                resourceId,
                auxiliary0,
                auxiliary1,
                auxiliary2,
                pixelShaderShadowSlot,
                0,
                4,
                0,
                payload);
            if (resolution != BindingCaptureFailure::none) {
                return resolution;
            }
            std::size_t qualifiedIndex{ invalidQualifiedShadowResourceIndex };
            return qualifyShadowResource(
                reinterpret_cast<ID3D11ShaderResourceView*>(
                    payload.resolvedShaderResourceView),
                payload,
                qualifiedIndex);
        }

        [[nodiscard]] BindingCaptureFailure buildDepthBindingCapture(
            void* packetBuilder,
            std::uint32_t slot,
            std::int32_t resourceId,
            std::int32_t auxiliary0,
            std::int32_t auxiliary1,
            std::int32_t auxiliary2,
            BindingCapturePayload& payload) noexcept
        {
            const auto resolution = resolveBindingCapture(
                packetBuilder,
                slot,
                resourceId,
                auxiliary0,
                auxiliary1,
                auxiliary2,
                pixelShaderDepthSlot,
                0,
                0,
                0,
                payload);
            if (resolution != BindingCaptureFailure::none) {
                return resolution;
            }
            std::size_t qualifiedIndex{ invalidQualifiedDepthResourceIndex };
            return qualifyDepthResource(
                reinterpret_cast<ID3D11ShaderResourceView*>(
                    payload.resolvedShaderResourceView),
                payload,
                qualifiedIndex);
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

        void publishDepthBindingObservation(
            const BindingCapturePayload& payload,
            BindingCaptureFailure failure) noexcept
        {
            if (depthBindingCaptureWriter.test_and_set(
                    std::memory_order_acquire)) {
                rejectedDepthBindingCaptures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            depthBindingCaptureSequence.fetch_add(
                1,
                std::memory_order_acq_rel);
            capturedDepthBindingFailureStage.store(
                static_cast<std::uint32_t>(failure),
                std::memory_order_relaxed);
            capturedDepthPacketBuilder.store(
                payload.packetBuilder,
                std::memory_order_relaxed);
            capturedDepthBindingSlot.store(
                payload.bindingSlot,
                std::memory_order_relaxed);
            capturedDepthResourceId.store(
                payload.resourceId,
                std::memory_order_relaxed);
            capturedDepthAuxiliary0.store(
                payload.auxiliary0,
                std::memory_order_relaxed);
            capturedDepthAuxiliary1.store(
                payload.auxiliary1,
                std::memory_order_relaxed);
            capturedDepthAuxiliary2.store(
                payload.auxiliary2,
                std::memory_order_relaxed);
            capturedDepthRemappedResourceIndex.store(
                payload.remappedResourceIndex,
                std::memory_order_relaxed);
            capturedDepthResolvedResourceEntry.store(
                payload.resolvedResourceEntry,
                std::memory_order_relaxed);
            capturedDepthPacketResourceEntry.store(
                payload.packetResourceEntry,
                std::memory_order_relaxed);
            capturedDepthPacketEntryMatches.store(
                payload.packetEntryMatches,
                std::memory_order_relaxed);
            capturedDepthResolvedShaderResourceView.store(
                payload.resolvedShaderResourceView,
                std::memory_order_relaxed);
            capturedDepthTextureIdentity.store(
                payload.textureIdentity,
                std::memory_order_relaxed);
            capturedDepthTextureWidth.store(
                payload.textureWidth,
                std::memory_order_relaxed);
            capturedDepthTextureHeight.store(
                payload.textureHeight,
                std::memory_order_relaxed);
            capturedDepthTextureArraySize.store(
                payload.textureArraySize,
                std::memory_order_relaxed);
            capturedDepthTextureMipLevels.store(
                payload.textureMipLevels,
                std::memory_order_relaxed);
            capturedDepthTextureFormat.store(
                payload.textureFormat,
                std::memory_order_relaxed);
            capturedDepthTextureBindFlags.store(
                payload.textureBindFlags,
                std::memory_order_relaxed);
            capturedDepthTextureSampleCount.store(
                payload.textureSampleCount,
                std::memory_order_relaxed);
            capturedDepthViewFormat.store(
                payload.viewFormat,
                std::memory_order_relaxed);
            capturedDepthViewDimension.store(
                payload.viewDimension,
                std::memory_order_relaxed);
            capturedDepthViewMostDetailedMip.store(
                payload.viewMostDetailedMip,
                std::memory_order_relaxed);
            capturedDepthViewMipLevels.store(
                payload.viewMipLevels,
                std::memory_order_relaxed);
            capturedDepthTextureContractValid.store(
                payload.textureContractValid,
                std::memory_order_relaxed);
            depthBindingCaptureSequence.fetch_add(
                1,
                std::memory_order_release);
            if (failure == BindingCaptureFailure::none) {
                successfulDepthBindingCaptures.fetch_add(
                    1,
                    std::memory_order_release);
            } else {
                rejectedDepthBindingCaptures.fetch_add(
                    1,
                    std::memory_order_release);
            }
            depthBindingCaptureWriter.clear(std::memory_order_release);
            queueFirstDepthBindingCaptureReport();
        }


        void __fastcall hookTechniqueSetup(
            void* receiver,
            void* pass,
            void* compiledProgram,
            void* techniqueState) noexcept
        {
            std::uint32_t descriptor{};
            const auto descriptorReadable = readValue(
                pass,
                passDescriptorOffset,
                descriptor);
            const auto directional = descriptorReadable &&
                (descriptor & directionalDescriptorMask) != 0 &&
                (descriptor & ambientDescriptorMask) == 0 &&
                (descriptor & characterDescriptorMask) == 0;
            DFLightInlineProducerSnapshot producer;
            if (directional) {
                (void)captureInlineProducerInputs(
                    pass,
                    techniqueState,
                    descriptor,
                    producer);
            }
            originalTechniqueSetup(
                receiver,
                pass,
                compiledProgram,
                techniqueState);
            invocations.fetch_add(1, std::memory_order_relaxed);
            captureDirectionalConstants(
                compiledProgram,
                techniqueState,
                descriptorReadable,
                descriptor,
                producer);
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
            const auto failure = buildShadowBindingCapture(
                packetBuilder,
                slot,
                resourceId,
                auxiliary0,
                auxiliary1,
                auxiliary2,
                payload);
            if (failure == BindingCaptureFailure::none) {
                activeShadowResourceEntry.store(
                    payload.resolvedResourceEntry,
                    std::memory_order_release);
                if (payload.resourceAlreadyQualified) {
                    return;
                }
            }
            publishBindingObservation(payload, failure);
        }

        void __fastcall hookPixelDepthPacketStage(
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
            depthBindingCallInvocations.fetch_add(
                1,
                std::memory_order_relaxed);
            const auto attempt = depthBindingCaptureAttempts.fetch_add(
                                     1,
                                     std::memory_order_relaxed) +
                1;
            if (qualifiedDepthResourceCount.load(
                    std::memory_order_acquire) == 0 &&
                attempt > maximumBindingCaptureAttempts) {
                return;
            }

            BindingCapturePayload payload;
            const auto failure = buildDepthBindingCapture(
                packetBuilder,
                slot,
                resourceId,
                auxiliary0,
                auxiliary1,
                auxiliary2,
                payload);
            if (failure == BindingCaptureFailure::none) {
                activeDepthResourceEntry.store(
                    payload.resolvedResourceEntry,
                    std::memory_order_release);
                if (payload.resourceAlreadyQualified) {
                    return;
                }
            }
            publishDepthBindingObservation(payload, failure);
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
                const auto nativeScaleLocations =
                    capturedNativeScaleLocations.load(
                        std::memory_order_relaxed);
                output.viewportScaleLocation =
                    static_cast<std::uint8_t>(
                        nativeScaleLocations & 0xFFu);
                output.depthUvScaleLocation =
                    static_cast<std::uint8_t>(
                        (nativeScaleLocations >> 8) & 0xFFu);
                output.shadowFilterLocation =
                    static_cast<std::uint8_t>(
                        (nativeScaleLocations >> 16) & 0xFFu);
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
                output.shadowFilterValid = (validMask & (1u << 5)) != 0;
                output.viewportScaleValid =
                    (validMask & (1u << 3)) != 0;
                output.depthUvScaleValid =
                    (validMask & (1u << 4)) != 0;
                for (std::size_t index = 0;
                     index < auxiliaryFloatCount;
                     ++index) {
                    output.splitBlend[index] = std::bit_cast<float>(
                        capturedSplitBlend[index].load(
                            std::memory_order_relaxed));
                    output.splitDistances[index] = std::bit_cast<float>(
                        capturedSplitDistances[index].load(
                            std::memory_order_relaxed));
                    output.shadowFilter[index] = std::bit_cast<float>(
                        capturedShadowFilter[index].load(
                            std::memory_order_relaxed));
                }
                for (std::size_t index = 0;
                     index < shadowProjectionFloatCount;
                     ++index) {
                    output.projection[index] = std::bit_cast<float>(
                        capturedProjection[index].load(
                            std::memory_order_relaxed));
                }
                for (std::size_t index = 0;
                     index < nativeScaleFloatCount;
                     ++index) {
                    output.viewportScale[index] = std::bit_cast<float>(
                        capturedViewportScale[index].load(
                            std::memory_order_relaxed));
                    output.depthUvScale[index] = std::bit_cast<float>(
                        capturedDepthUvScale[index].load(
                            std::memory_order_relaxed));
                }
                for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                    for (std::size_t component = 0;
                         component < originComponentCount;
                         ++component) {
                        const auto index = eye * originComponentCount +
                            component;
                        output.origin[eye][component] = std::bit_cast<float>(
                            capturedOriginBits[index].load(
                                std::memory_order_relaxed));
                    }
                    output.origin[eye][3] = 0.0f;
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
                readPublishedInlineProducerInputs(output.producer);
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
                    output.originValid = true;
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
                output.qualifiedResourceIndex =
                    currentQualifiedShadowResourceIndex.load(
                        std::memory_order_relaxed);
                const auto after =
                    bindingCaptureSequence.load(std::memory_order_acquire);
                if (before == after && (after & 1u) == 0) {
                    output.bindingCaptureStable = true;
                    return;
                }
            }
        }

        void readPublishedDepthBindingCapture(
            DFLightDepthBindingSnapshot& output) noexcept
        {
            for (std::size_t attempt = 0; attempt < 4; ++attempt) {
                const auto before = depthBindingCaptureSequence.load(
                    std::memory_order_acquire);
                if ((before & 1u) != 0) {
                    continue;
                }
                output.failureStage = capturedDepthBindingFailureStage.load(
                    std::memory_order_relaxed);
                output.packetBuilder = capturedDepthPacketBuilder.load(
                    std::memory_order_relaxed);
                output.bindingSlot = capturedDepthBindingSlot.load(
                    std::memory_order_relaxed);
                output.resourceId = capturedDepthResourceId.load(
                    std::memory_order_relaxed);
                output.auxiliary0 = capturedDepthAuxiliary0.load(
                    std::memory_order_relaxed);
                output.auxiliary1 = capturedDepthAuxiliary1.load(
                    std::memory_order_relaxed);
                output.auxiliary2 = capturedDepthAuxiliary2.load(
                    std::memory_order_relaxed);
                output.remappedResourceIndex =
                    capturedDepthRemappedResourceIndex.load(
                        std::memory_order_relaxed);
                output.resolvedResourceEntry =
                    capturedDepthResolvedResourceEntry.load(
                        std::memory_order_relaxed);
                output.packetResourceEntry =
                    capturedDepthPacketResourceEntry.load(
                        std::memory_order_relaxed);
                output.packetEntryMatches =
                    capturedDepthPacketEntryMatches.load(
                        std::memory_order_relaxed);
                output.resolvedShaderResourceView =
                    capturedDepthResolvedShaderResourceView.load(
                        std::memory_order_relaxed);
                output.textureIdentity = capturedDepthTextureIdentity.load(
                    std::memory_order_relaxed);
                output.textureWidth = capturedDepthTextureWidth.load(
                    std::memory_order_relaxed);
                output.textureHeight = capturedDepthTextureHeight.load(
                    std::memory_order_relaxed);
                output.textureArraySize = capturedDepthTextureArraySize.load(
                    std::memory_order_relaxed);
                output.textureMipLevels = capturedDepthTextureMipLevels.load(
                    std::memory_order_relaxed);
                output.textureFormat = capturedDepthTextureFormat.load(
                    std::memory_order_relaxed);
                output.textureBindFlags = capturedDepthTextureBindFlags.load(
                    std::memory_order_relaxed);
                output.textureSampleCount =
                    capturedDepthTextureSampleCount.load(
                        std::memory_order_relaxed);
                output.viewFormat = capturedDepthViewFormat.load(
                    std::memory_order_relaxed);
                output.viewDimension = capturedDepthViewDimension.load(
                    std::memory_order_relaxed);
                output.viewMostDetailedMip =
                    capturedDepthViewMostDetailedMip.load(
                        std::memory_order_relaxed);
                output.viewMipLevels = capturedDepthViewMipLevels.load(
                    std::memory_order_relaxed);
                output.textureContractValid =
                    capturedDepthTextureContractValid.load(
                        std::memory_order_relaxed);
                output.qualifiedResourceIndex =
                    currentQualifiedDepthResourceIndex.load(
                        std::memory_order_relaxed);
                const auto after = depthBindingCaptureSequence.load(
                    std::memory_order_acquire);
                if (before == after && (after & 1u) == 0) {
                    output.stable = true;
                    return;
                }
            }
        }

        void readDirectionalLightConstants(
            DFLightGpuBindingSnapshot::DirectionalLightConstants& output)
            noexcept
        {
            output = {};
            const auto phase = directionalLightCapturePhase.load(
                std::memory_order_acquire);
            output.copyIssued =
                phase != DirectionalLightCapturePhase::idle;
            output.complete =
                phase == DirectionalLightCapturePhase::complete;
            output.failed = phase == DirectionalLightCapturePhase::failed;
            output.valid = directionalLightCaptureValid.load(
                std::memory_order_acquire);
            output.attempts = directionalLightCaptureAttempts.load(
                std::memory_order_relaxed);
            output.pendingMaps = directionalLightPendingMaps.load(
                std::memory_order_relaxed);
            output.result = directionalLightCaptureResult.load(
                std::memory_order_relaxed);
            if (!output.complete) {
                return;
            }

            const auto readRegister = [](
                                          std::size_t registerIndex,
                                          std::array<float, 4>& values) {
                const auto first = registerIndex *
                    directionalLightRegisterComponents;
                for (std::size_t component = 0;
                     component < directionalLightRegisterComponents;
                     ++component) {
                    values[component] = std::bit_cast<float>(
                        capturedDirectionalLightBits[first + component].load(
                            std::memory_order_relaxed));
                }
            };
            readRegister(
                directionalLightViewportRegister,
                output.viewportScale);
            readRegister(
                directionalLightFirstEyeRegister,
                output.direction[0]);
            readRegister(
                directionalLightSecondEyeRegister,
                output.direction[1]);
            readRegister(directionalLightColorRegister, output.color);

            float differenceSquared{};
            for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                float normSquared{};
                for (std::size_t component = 0; component < 3; ++component) {
                    normSquared += output.direction[eye][component] *
                        output.direction[eye][component];
                }
                output.directionNorm[eye] = std::sqrt(normSquared);
            }
            for (std::size_t component = 0; component < 3; ++component) {
                const auto difference = output.direction[0][component] -
                    output.direction[1][component];
                differenceSquared += difference * difference;
            }
            output.eyeDirectionDifference = std::sqrt(differenceSquared);
        }

        [[nodiscard]] bool readGpuBindingSnapshot(
            DFLightGpuBindingSnapshot& output) noexcept
        {
            output = {};
            readDirectionalLightConstants(output.directionalLightConstants);
            output.observations =
                gpuBindingObservations.load(std::memory_order_relaxed);
            output.qualifiedPairs =
                gpuQualifiedBindingPairs.load(std::memory_order_relaxed);
            output.contendedPublications =
                gpuBindingContendedPublications.load(
                    std::memory_order_relaxed);
            output.shaderCreationObservations =
                pixelShaderCreationObservations.load(
                    std::memory_order_relaxed);
            output.verifiedShaderCreations =
                verifiedVrDFLightPixelShaderCreations.load(
                    std::memory_order_acquire);
            output.shaderBindingObservations =
                pixelShaderBindingObservations.load(
                    std::memory_order_relaxed);
            output.verifiedShaderBindings =
                verifiedVrDFLightPixelShaderBindings.load(
                    std::memory_order_relaxed);
            output.constantSnapshotBindingId =
                gpuConstantSnapshotBindingId.load(
                    std::memory_order_acquire);
            output.constantSnapshotCopies =
                gpuConstantSnapshotCopies.load(
                    std::memory_order_relaxed);
            output.constantSnapshotFailures =
                gpuConstantSnapshotFailures.load(
                    std::memory_order_relaxed);
            output.constantSnapshotContentions =
                gpuConstantSnapshotContentions.load(
                    std::memory_order_relaxed);
            output.dFLightConstantSnapshot =
                reinterpret_cast<std::uintptr_t>(
                    gpuDFLightConstantSnapshot.load(
                        std::memory_order_acquire));
            output.stereoConstantSnapshot =
                reinterpret_cast<std::uintptr_t>(
                    gpuStereoConstantSnapshot.load(
                        std::memory_order_acquire));
            output.cameraConstantSnapshot =
                reinterpret_cast<std::uintptr_t>(
                    gpuCameraConstantSnapshot.load(
                        std::memory_order_acquire));
            output.constantSnapshotsReady =
                output.constantSnapshotBindingId != 0 &&
                output.constantSnapshotCopies != 0 &&
                output.dFLightConstantSnapshot != 0 &&
                output.stereoConstantSnapshot != 0 &&
                output.cameraConstantSnapshot != 0;
            for (std::size_t attempt = 0; attempt < 4; ++attempt) {
                const auto before =
                    gpuBindingSequence.load(std::memory_order_acquire);
                if ((before & 1u) != 0) {
                    continue;
                }
                output.context =
                    gpuBoundContext.load(std::memory_order_relaxed);
                output.pixelShader =
                    gpuBoundPixelShader.load(std::memory_order_relaxed);
                output.pixelShaderRegistryIndex =
                    gpuBoundPixelShaderRegistryIndex.load(
                        std::memory_order_relaxed);
                output.pixelShaderBytecodeLength =
                    gpuBoundPixelShaderBytecodeLength.load(
                        std::memory_order_relaxed);
                for (std::size_t index = 0;
                     index < output.pixelShaderChecksumWords.size();
                     ++index) {
                    output.pixelShaderChecksumWords[index] =
                        gpuBoundPixelShaderChecksumWords[index].load(
                            std::memory_order_relaxed);
                }
                output.pixelShaderVerified =
                    gpuBoundPixelShaderVerified.load(
                        std::memory_order_relaxed);
                output.depthView =
                    gpuBoundDepthView.load(std::memory_order_relaxed);
                output.shadowView =
                    gpuBoundShadowView.load(std::memory_order_relaxed);
                output.qualifiedDepthResourceIndex =
                    gpuBoundDepthResourceIndex.load(
                        std::memory_order_relaxed);
                output.qualifiedShadowResourceIndex =
                    gpuBoundShadowResourceIndex.load(
                        std::memory_order_relaxed);
                output.qualifiedComparisonSamplerIndex =
                    gpuBoundComparisonSamplerIndex.load(
                        std::memory_order_relaxed);
                output.qualifiedNativeDFLightConstantBufferIndex =
                    gpuBoundNativeDFLightConstantBufferIndex.load(
                        std::memory_order_relaxed);
                output.qualifiedNativeStereoConstantBufferIndex =
                    gpuBoundNativeStereoConstantBufferIndex.load(
                        std::memory_order_relaxed);
                output.qualifiedNativeCameraConstantBufferIndex =
                    gpuBoundNativeCameraConstantBufferIndex.load(
                        std::memory_order_relaxed);
                const auto after =
                    gpuBindingSequence.load(std::memory_order_acquire);
                if (before == after && (after & 1u) == 0) {
                    const auto samplerCount =
                        qualifiedComparisonSamplerCount.load(
                            std::memory_order_acquire);
                    if (output.qualifiedComparisonSamplerIndex < samplerCount &&
                        output.qualifiedComparisonSamplerIndex <
                            maximumQualifiedComparisonSamplers) {
                        const auto index =
                            output.qualifiedComparisonSamplerIndex;
                        output.comparisonSampler =
                            reinterpret_cast<std::uintptr_t>(
                                qualifiedComparisonSamplerOwners[index].Get());
                        const auto& description =
                            qualifiedComparisonSamplerDescriptions[index];
                        output.comparisonSamplerFilter =
                            static_cast<std::uint32_t>(description.Filter);
                        output.comparisonSamplerAddressU =
                            static_cast<std::uint32_t>(description.AddressU);
                        output.comparisonSamplerAddressV =
                            static_cast<std::uint32_t>(description.AddressV);
                        output.comparisonSamplerAddressW =
                            static_cast<std::uint32_t>(description.AddressW);
                        output.comparisonFunction = static_cast<std::uint32_t>(
                            description.ComparisonFunc);
                    }
                    const auto dFLightConstantBufferCount =
                        qualifiedNativeDFLightConstantBufferCount.load(
                            std::memory_order_acquire);
                    if (output.qualifiedNativeDFLightConstantBufferIndex <
                            dFLightConstantBufferCount &&
                        output.qualifiedNativeDFLightConstantBufferIndex <
                            maximumQualifiedNativeConstantBuffers) {
                        const auto index =
                            output.qualifiedNativeDFLightConstantBufferIndex;
                        output.nativeDFLightConstantBuffer =
                            reinterpret_cast<std::uintptr_t>(
                                qualifiedNativeDFLightConstantBufferOwners[
                                    index].Get());
                        output.nativeDFLightConstantBufferBytes =
                            qualifiedNativeDFLightConstantBufferDescriptions[
                                index].ByteWidth;
                    }
                    const auto stereoConstantBufferCount =
                        qualifiedNativeStereoConstantBufferCount.load(
                            std::memory_order_acquire);
                    if (output.qualifiedNativeStereoConstantBufferIndex <
                            stereoConstantBufferCount &&
                        output.qualifiedNativeStereoConstantBufferIndex <
                            maximumQualifiedNativeConstantBuffers) {
                        const auto index =
                            output.qualifiedNativeStereoConstantBufferIndex;
                        output.nativeStereoConstantBuffer =
                            reinterpret_cast<std::uintptr_t>(
                                qualifiedNativeStereoConstantBufferOwners[
                                    index].Get());
                        output.nativeStereoConstantBufferBytes =
                            qualifiedNativeStereoConstantBufferDescriptions[
                                index].ByteWidth;
                    }
                    const auto cameraConstantBufferCount =
                        qualifiedNativeCameraConstantBufferCount.load(
                            std::memory_order_acquire);
                    if (output.qualifiedNativeCameraConstantBufferIndex <
                            cameraConstantBufferCount &&
                        output.qualifiedNativeCameraConstantBufferIndex <
                            maximumQualifiedNativeConstantBuffers) {
                        const auto index =
                            output.qualifiedNativeCameraConstantBufferIndex;
                        output.nativeCameraConstantBuffer =
                            reinterpret_cast<std::uintptr_t>(
                                qualifiedNativeCameraConstantBufferOwners[
                                    index].Get());
                        output.nativeCameraConstantBufferBytes =
                            qualifiedNativeCameraConstantBufferDescriptions[
                                index].ByteWidth;
                    }
                    output.bindingId = after >> 1;
                    output.stable = after != 0 &&
                        output.pixelShader != 0 &&
                        output.pixelShaderRegistryIndex <
                            maximumVerifiedVrDFLightPixelShaders &&
                        output.pixelShaderBytecodeLength >= 20 &&
                        output.pixelShaderVerified &&
                        output.qualifiedDepthResourceIndex <
                            maximumQualifiedDepthResources &&
                        output.qualifiedShadowResourceIndex <
                            maximumQualifiedShadowResources &&
                        output.qualifiedComparisonSamplerIndex <
                            maximumQualifiedComparisonSamplers &&
                        output.comparisonSampler != 0 &&
                        output.qualifiedNativeDFLightConstantBufferIndex <
                            maximumQualifiedNativeConstantBuffers &&
                        output.qualifiedNativeStereoConstantBufferIndex <
                            maximumQualifiedNativeConstantBuffers &&
                        output.qualifiedNativeCameraConstantBufferIndex <
                            maximumQualifiedNativeConstantBuffers &&
                        output.nativeDFLightConstantBuffer != 0 &&
                        output.nativeStereoConstantBuffer != 0 &&
                        output.nativeCameraConstantBuffer != 0;
                    return output.stable;
                }
            }
            return false;
        }
    }

    void stageGfsdkDirectionalPassInputs(
        const GfsdkViewerDescPair& viewers,
        bool godraysDataValid,
        float intensity) noexcept
    {
        GfsdkDirectionalPassInputs inputs{
            .published = true,
            .viewers = viewers,
            .source = {
                .valid = godraysDataValid,
                .qualityIndex = 3u,
                .gridDivisor = 1u,
                .intensity = intensity,
                .atmosphericFogEnabled = false
            }
        };
        std::scoped_lock lock(gfsdkDirectionalPassInputsMutex);
        stagedGfsdkDirectionalPassInputs = inputs;
    }

    bool acquireGfsdkDirectionalProbeInputs(
        GfsdkLightDescAssembly& light,
        GfsdkDirectionalPassAssembly& pass) noexcept
    {
        const auto snapshot = dFLightShadowDiagnosticSnapshot();
        const auto inputs = assembleStagedGfsdkDirectionalProbeInputs(
            snapshot.gpuBinding.directionalLightConstants);
        light = inputs.light;
        pass = inputs.pass;
        return inputs.published && light.valid && pass.valid;
    }

    bool acquireGfsdkDirectionalFrameInputs(
        const GfsdkViewerDescPair& viewers,
        bool godraysDataValid,
        float intensity,
        GfsdkLightDescAssembly& light,
        GfsdkDirectionalPassAssembly& pass) noexcept
    {
        DFLightGpuBindingSnapshot binding;
        if (!readGpuBindingSnapshot(binding)) {
            light = {};
            pass = {};
            return false;
        }
        const GfsdkDirectionalPassInputs frameInputs{
            .published = true,
            .viewers = viewers,
            .source = {
                .valid = godraysDataValid,
                .qualityIndex = 3u,
                .gridDivisor = 1u,
                .intensity = intensity,
                .atmosphericFogEnabled = false
            }
        };
        const auto inputs = assembleGfsdkDirectionalProbeInputs(
            binding.directionalLightConstants,
            frameInputs);
        light = inputs.light;
        pass = inputs.pass;
        return inputs.published && light.valid && pass.valid;
    }

    bool installDFLightShadowDiagnostic() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        if (installed.load(std::memory_order_acquire)) {
            return ownsTechniqueHook() && ownsPixelShadowPacketCall() &&
                ownsPixelDepthPacketCall() &&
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
            viewportScaleIdentityRva + viewportScaleIdentity.size() >
                executableImageSize ||
            depthUvScaleIdentityRva + depthUvScaleIdentity.size() >
                executableImageSize ||
            shadowFilterIdentityRva + shadowFilterIdentity.size() >
                executableImageSize ||
            shadowProjectionIdentityRva + shadowProjectionIdentity.size() >
                executableImageSize ||
            inlineProducerSelectionIdentityRva +
                    inlineProducerSelectionIdentity.size() >
                executableImageSize ||
            inlineProducerSourceIdentityRva +
                    inlineProducerSourceIdentity.size() >
                executableImageSize ||
            inlineProducerProviderIdentityRva +
                    inlineProducerProviderIdentity.size() >
                executableImageSize ||
            inlineProducerBit18RouteIdentityRva +
                    inlineProducerBit18RouteIdentity.size() >
                executableImageSize ||
            inlineProducerZeroFlagIdentityRva +
                    inlineProducerZeroFlagIdentity.size() >
                executableImageSize ||
            inlineProducerBit24RouteIdentityRva +
                    inlineProducerBit24RouteIdentity.size() >
                executableImageSize ||
            inlineProducerViewIdentityRva +
                    inlineProducerViewIdentity.size() >
                executableImageSize ||
            inlineProducerOutputIdentityRva +
                    inlineProducerOutputIdentity.size() >
                executableImageSize ||
            activeShadowPacketPathRva +
                    activeShadowPacketPathIdentity.size() >
                executableImageSize ||
            pixelShadowPacketCallsiteRva +
                    originalPixelShadowPacketCall.size() >
                executableImageSize ||
            pixelDepthPacketPathRva + pixelDepthPacketPathIdentity.size() >
                executableImageSize ||
            pixelDepthPacketCallsiteRva +
                    originalPixelDepthPacketCall.size() >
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
        const auto depthCallsite =
            moduleBase + pixelDepthPacketCallsiteRva;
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
                viewportScaleIdentityRva,
                viewportScaleIdentity) ||
            !exactExecutableIdentity(
                depthUvScaleIdentityRva,
                depthUvScaleIdentity) ||
            !exactExecutableIdentity(
                shadowFilterIdentityRva,
                shadowFilterIdentity) ||
            !exactExecutableIdentity(
                shadowProjectionIdentityRva,
                shadowProjectionIdentity) ||
            !exactExecutableIdentity(
                inlineProducerSelectionIdentityRva,
                inlineProducerSelectionIdentity) ||
            !exactExecutableIdentity(
                inlineProducerSourceIdentityRva,
                inlineProducerSourceIdentity) ||
            !exactExecutableIdentity(
                inlineProducerProviderIdentityRva,
                inlineProducerProviderIdentity) ||
            !exactExecutableIdentity(
                inlineProducerBit18RouteIdentityRva,
                inlineProducerBit18RouteIdentity) ||
            !exactExecutableIdentity(
                inlineProducerZeroFlagIdentityRva,
                inlineProducerZeroFlagIdentity) ||
            !exactExecutableIdentity(
                inlineProducerBit24RouteIdentityRva,
                inlineProducerBit24RouteIdentity) ||
            !exactExecutableIdentity(
                inlineProducerViewIdentityRva,
                inlineProducerViewIdentity) ||
            !exactExecutableIdentity(
                inlineProducerOutputIdentityRva,
                inlineProducerOutputIdentity) ||
            !exactExecutableIdentity(
                activeShadowPacketPathRva,
                activeShadowPacketPathIdentity) ||
            !exactExecutableIdentity(
                pixelDepthPacketPathRva,
                pixelDepthPacketPathIdentity) ||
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
            !runtime::matchesProcessBytes(
                depthCallsite,
                originalPixelDepthPacketCall) ||
            !runtime::callTargets(
                depthCallsite,
                expectedPacketResourceStage) ||
            !isReadableRange(
                image + resourceBindingObjectRva,
                resourceIdRemapOffset + sizeof(std::int32_t))) {
            logging::critical(
                "DFLight shadow diagnostic live VR packet/technique exact-t3/t5 identity gate failed.");
            return false;
        }
        identityVerified.store(true, std::memory_order_release);
        bindingIdentityVerified.store(true, std::memory_order_release);
        depthBindingIdentityVerified.store(true, std::memory_order_release);
        originalTechniqueSetup =
            reinterpret_cast<TechniqueSetupFunction>(expectedTechnique);
        originalPixelResourcePacketStage =
            reinterpret_cast<PacketResourceStageFunction>(
                expectedPacketResourceStage);
        techniqueSetupCell = techniqueCell;
        pixelShadowPacketCallsite = packetCallsite;
        pixelDepthPacketCallsite = depthCallsite;
        executableImage = image;
        executableImageExtent = executableImageSize;
        pixelShadowPacketPatch.configure(
            packetCallsite,
            originalPixelShadowPacketCall);
        pixelDepthPacketPatch.configure(
            depthCallsite,
            originalPixelDepthPacketCall);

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
            pixelDepthPacketCallsite = 0;
            logging::critical(
                "DFLight slot-3 patch failed (owned={}, protectionRestored={}, rolledBack={}).",
                techniqueOutcome.owned,
                techniqueOutcome.protectionRestored,
                techniqueOutcome.rolledBack);
            return false;
        }

        const auto rollbackTransaction = [&]() noexcept {
            const auto depthCallRestored = pixelDepthPacketPatch.rollback();
            const auto packetCallRestored = pixelShadowPacketPatch.rollback();
            const auto techniqueRollback = patchPointerCell(
                techniqueCell,
                reinterpret_cast<void*>(&hookTechniqueSetup),
                expectedTechnique);
            const auto techniqueStillOwned = ownsTechniqueHook();
            const auto packetCallStillOwned = ownsPixelShadowPacketCall();
            const auto depthCallStillOwned = ownsPixelDepthPacketCall();
            if (!techniqueStillOwned) {
                originalTechniqueSetup = nullptr;
                techniqueSetupCell = nullptr;
            }
            if (!packetCallStillOwned && !depthCallStillOwned) {
                originalPixelResourcePacketStage = nullptr;
            }
            if (!packetCallStillOwned) {
                pixelShadowPacketCallsite = 0;
            }
            if (!depthCallStillOwned) {
                pixelDepthPacketCallsite = 0;
            }
            protectionRestored.store(false, std::memory_order_release);
            installed.store(false, std::memory_order_release);
            logging::critical(
                "DFLight packet call patch failed; rollback=[depthCallRestored={},shadowCallRestored={},depthCallStillOwned={},shadowCallStillOwned={},techniqueStillOwned={},techniqueProtectionRestored={},techniqueRolledBack={}].",
                depthCallRestored,
                packetCallRestored,
                depthCallStillOwned,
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
            pixelDepthPacketPatch.markPotentiallyInstalled();
            const auto depthOriginal = F4SE::GetTrampoline().write_call<5>(
                depthCallsite,
                hookPixelDepthPacketStage);
            const auto depthCaptured =
                pixelDepthPacketPatch.captureInstalledBytes();
            if (depthOriginal != expectedPacketResourceStage ||
                !depthCaptured) {
                rollbackTransaction();
                return false;
            }
        } catch (const std::exception& error) {
            rollbackTransaction();
            logging::critical(
                "DFLight packet call patch threw an exception: {}",
                error.what());
            return false;
        } catch (...) {
            rollbackTransaction();
            logging::critical(
                "DFLight packet call patch threw an unknown exception.");
            return false;
        }

        protectionRestored.store(true, std::memory_order_release);
        installed.store(true, std::memory_order_release);
        logging::info(
            "Installed verified Fallout4VR DFLight shadow diagnostics (slot-2 cell=0x{:X}, slot-3 cell=0x{:X}, packet PS callsites=[t3=0x{:X},t5=0x{:X}], packet stage=0x{:X}, alternate inline producer identities=[provider=0x{:X},bit18=0x{:X},zero=0x{:X},selection=0x{:X},source=0x{:X},bit24=0x{:X},view=0x{:X},output=0x{:X}]).",
            reinterpret_cast<std::uintptr_t>(packetCell),
            reinterpret_cast<std::uintptr_t>(techniqueCell),
            pixelDepthPacketCallsite,
            pixelShadowPacketCallsite,
            expectedPacketResourceStage,
            moduleBase + inlineProducerProviderIdentityRva,
            moduleBase + inlineProducerBit18RouteIdentityRva,
            moduleBase + inlineProducerZeroFlagIdentityRva,
            moduleBase + inlineProducerSelectionIdentityRva,
            moduleBase + inlineProducerSourceIdentityRva,
            moduleBase + inlineProducerBit24RouteIdentityRva,
            moduleBase + inlineProducerViewIdentityRva,
            moduleBase + inlineProducerOutputIdentityRva);
        return true;
    }

    bool ownsDFLightShadowDiagnosticHook() noexcept
    {
        // This is intentionally an any-owned test. A partial installation
        // failure must keep the DLL resident while the published vtable entry
        // or any executable callsite still targets plugin code.
        return ownsTechniqueHook() || ownsPixelShadowPacketCall() ||
            ownsPixelDepthPacketCall();
    }

    DFLightShadowDiagnosticSnapshot
        dFLightShadowDiagnosticSnapshot() noexcept
    {
        DFLightShadowDiagnosticSnapshot result;
        result.installed = installed.load(std::memory_order_acquire);
        result.techniqueVtableOwned = ownsTechniqueHook();
        result.bindingCallOwned = ownsPixelShadowPacketCall();
        result.depthBindingCallOwned = ownsPixelDepthPacketCall();
        result.vtableOwned = result.techniqueVtableOwned;
        result.identityVerified =
            identityVerified.load(std::memory_order_acquire);
        result.bindingIdentityVerified =
            bindingIdentityVerified.load(std::memory_order_acquire);
        result.depthBindingIdentityVerified =
            depthBindingIdentityVerified.load(std::memory_order_acquire);
        result.protectionRestored =
            protectionRestored.load(std::memory_order_acquire);
        result.invocations = invocations.load(std::memory_order_relaxed);
        result.directionalInvocations =
            directionalInvocations.load(std::memory_order_relaxed);
        result.rejectedCaptures =
            rejectedCaptures.load(std::memory_order_relaxed);
        result.resourcePairingFailures =
            resourcePairingFailures.load(std::memory_order_relaxed);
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
        result.nativeDepth.callOwned = result.depthBindingCallOwned;
        result.nativeDepth.identityVerified =
            result.depthBindingIdentityVerified;
        result.nativeDepth.callInvocations =
            depthBindingCallInvocations.load(std::memory_order_relaxed);
        result.nativeDepth.captureAttempts =
            depthBindingCaptureAttempts.load(std::memory_order_relaxed);
        result.nativeDepth.successfulCaptures =
            successfulDepthBindingCaptures.load(std::memory_order_acquire);
        result.nativeDepth.rejectedCaptures =
            rejectedDepthBindingCaptures.load(std::memory_order_relaxed);
        result.nativeDepth.firstReportQueued =
            firstDepthBindingReportQueued.load(std::memory_order_acquire);
        result.nativeDepth.firstReportCompleted =
            firstDepthBindingReportCompleted.load(std::memory_order_acquire);
        result.nativeDepth.firstReportQueueFailures =
            firstDepthBindingReportQueueFailures.load(
                std::memory_order_relaxed);
        readPublishedDepthBindingCapture(result.nativeDepth);
        (void)readGpuBindingSnapshot(result.gpuBinding);
        return result;
    }

    bool acquireQualifiedDFLightShadowResource(
        std::size_t resourceIndex,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output) noexcept
    {
        const auto count = qualifiedShadowResourceCount.load(
            std::memory_order_acquire);
        if (resourceIndex >= count ||
            resourceIndex >= maximumQualifiedShadowResources) {
            output.Reset();
            return false;
        }
        output = qualifiedShadowResourceOwners[resourceIndex];
        return true;
    }

    bool acquireQualifiedDFLightDepthResource(
        std::size_t resourceIndex,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output) noexcept
    {
        const auto count = qualifiedDepthResourceCount.load(
            std::memory_order_acquire);
        if (resourceIndex >= count ||
            resourceIndex >= maximumQualifiedDepthResources) {
            output.Reset();
            return false;
        }
        output = qualifiedDepthResourceOwners[resourceIndex];
        return true;
    }

    namespace
    {
        constexpr std::uint32_t nativeDFLightDepthSlot = 3;
        constexpr std::uint32_t nativeDFLightShadowSlot = 5;
        constexpr std::uint32_t nativeDFLightConstantBufferSlot = 2;
        constexpr std::uint32_t nativeDFLightStereoConstantBufferSlot = 8;
        constexpr std::uint32_t nativeDFLightCameraConstantBufferSlot = 12;
        constexpr std::uint32_t nativeDFLightConstantBufferBytes = 46 * 16;
        constexpr std::uint32_t nativeDFLightStereoConstantBufferBytes = 16;
        constexpr std::uint32_t nativeDFLightCameraConstantBufferBytes =
            51 * 16;
        constexpr std::size_t maximumDFLightBindingContexts = 16;
        constexpr std::size_t verifiedVrDFLightPixelShaderBytecodeSize =
            26152;
        constexpr std::array<std::byte, 16>
            verifiedVrDFLightPixelShaderChecksum{
                std::byte{ 0x12 }, std::byte{ 0x28 },
                std::byte{ 0x07 }, std::byte{ 0x87 },
                std::byte{ 0xD2 }, std::byte{ 0xA5 },
                std::byte{ 0x11 }, std::byte{ 0x0C },
                std::byte{ 0x82 }, std::byte{ 0x0F },
                std::byte{ 0x43 }, std::byte{ 0x37 },
                std::byte{ 0x51 }, std::byte{ 0xC8 },
                std::byte{ 0x46 }, std::byte{ 0x48 }
            };
        constexpr auto verifiedVrDFLightPixelShaderChecksumWords =
            std::bit_cast<std::array<std::uint32_t, 4>>(
                verifiedVrDFLightPixelShaderChecksum);

        [[nodiscard]] bool validDirectionalLightConstantCapture(
            const std::array<float,
                directionalLightCapturedFloatCount>& values) noexcept
        {
            for (const auto value : values) {
                if (!std::isfinite(value)) {
                    return false;
                }
            }
            if (values[0] <= 0.0f || values[1] <= 0.0f ||
                values[0] > maximumNativeScale ||
                values[1] > maximumNativeScale) {
                return false;
            }
            for (const auto registerIndex : {
                     directionalLightFirstEyeRegister,
                     directionalLightSecondEyeRegister }) {
                const auto first = registerIndex *
                    directionalLightRegisterComponents;
                float normSquared{};
                for (std::size_t component = 0; component < 3; ++component) {
                    normSquared += values[first + component] *
                        values[first + component];
                }
                const auto norm = std::sqrt(normSquared);
                if (norm < minimumDirectionalLightNorm ||
                    norm > maximumDirectionalLightNorm) {
                    return false;
                }
            }
            const auto colorFirst = directionalLightColorRegister *
                directionalLightRegisterComponents;
            for (std::size_t component = 0; component < 3; ++component) {
                const auto value = values[colorFirst + component];
                if (value < 0.0f || value > maximumDirectionalLightColor) {
                    return false;
                }
            }
            return true;
        }

        void advanceDirectionalLightConstantCapture(
            ID3D11DeviceContext* context,
            ID3D11Buffer* nativeConstantBuffer,
            const D3D11_BUFFER_DESC& nativeDescription) noexcept
        {
            auto phase = directionalLightCapturePhase.load(
                std::memory_order_acquire);
            if (phase == DirectionalLightCapturePhase::complete ||
                phase == DirectionalLightCapturePhase::failed || !context ||
                !nativeConstantBuffer) {
                return;
            }
            if (directionalLightCaptureWriter.test_and_set(
                    std::memory_order_acquire)) {
                return;
            }
            const auto releaseWriter = []() {
                directionalLightCaptureWriter.clear(
                    std::memory_order_release);
            };
            directionalLightCaptureAttempts.fetch_add(
                1,
                std::memory_order_relaxed);
            phase = directionalLightCapturePhase.load(
                std::memory_order_relaxed);

            if (phase == DirectionalLightCapturePhase::idle) {
                if (context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
                    releaseWriter();
                    return;
                }
                if (nativeDescription.ByteWidth !=
                    nativeDFLightConstantBufferBytes) {
                    directionalLightCaptureResult.store(
                        static_cast<std::uint32_t>(E_INVALIDARG),
                        std::memory_order_relaxed);
                    directionalLightCapturePhase.store(
                        DirectionalLightCapturePhase::failed,
                        std::memory_order_release);
                    releaseWriter();
                    return;
                }

                ID3D11Device* acquiredDevice{};
                context->GetDevice(&acquiredDevice);
                Microsoft::WRL::ComPtr<ID3D11Device> device;
                device.Attach(acquiredDevice);
                if (!device) {
                    directionalLightCaptureResult.store(
                        static_cast<std::uint32_t>(E_POINTER),
                        std::memory_order_relaxed);
                    directionalLightCapturePhase.store(
                        DirectionalLightCapturePhase::failed,
                        std::memory_order_release);
                    releaseWriter();
                    return;
                }

                D3D11_BUFFER_DESC stagingDescription{};
                stagingDescription.ByteWidth = nativeDescription.ByteWidth;
                stagingDescription.Usage = D3D11_USAGE_STAGING;
                stagingDescription.CPUAccessFlags = D3D11_CPU_ACCESS_READ;
                ID3D11Buffer* createdStaging{};
                const auto createResult = device->CreateBuffer(
                    &stagingDescription,
                    nullptr,
                    &createdStaging);
                if (FAILED(createResult) || !createdStaging) {
                    directionalLightCaptureResult.store(
                        static_cast<std::uint32_t>(
                            FAILED(createResult) ? createResult : E_POINTER),
                        std::memory_order_relaxed);
                    directionalLightCapturePhase.store(
                        DirectionalLightCapturePhase::failed,
                        std::memory_order_release);
                    releaseWriter();
                    return;
                }
                directionalLightCaptureContext = context;
                directionalLightCaptureStagingBuffer.Attach(createdStaging);
                context->CopyResource(
                    directionalLightCaptureStagingBuffer.Get(),
                    nativeConstantBuffer);
                directionalLightCaptureResult.store(
                    static_cast<std::uint32_t>(
                        DXGI_ERROR_WAS_STILL_DRAWING),
                    std::memory_order_relaxed);
                directionalLightCapturePhase.store(
                    DirectionalLightCapturePhase::copyIssued,
                    std::memory_order_release);
                phase = DirectionalLightCapturePhase::copyIssued;
            }

            if (phase != DirectionalLightCapturePhase::copyIssued ||
                directionalLightCaptureContext.Get() != context ||
                !directionalLightCaptureStagingBuffer) {
                releaseWriter();
                return;
            }

            D3D11_MAPPED_SUBRESOURCE mapped{};
            const auto mapResult = context->Map(
                directionalLightCaptureStagingBuffer.Get(),
                0,
                D3D11_MAP_READ,
                D3D11_MAP_FLAG_DO_NOT_WAIT,
                &mapped);
            directionalLightCaptureResult.store(
                static_cast<std::uint32_t>(mapResult),
                std::memory_order_relaxed);
            if (mapResult == DXGI_ERROR_WAS_STILL_DRAWING) {
                directionalLightPendingMaps.fetch_add(
                    1,
                    std::memory_order_relaxed);
                releaseWriter();
                return;
            }
            if (FAILED(mapResult) || !mapped.pData) {
                if (SUCCEEDED(mapResult)) {
                    context->Unmap(
                        directionalLightCaptureStagingBuffer.Get(),
                        0);
                    directionalLightCaptureResult.store(
                        static_cast<std::uint32_t>(E_POINTER),
                        std::memory_order_relaxed);
                }
                directionalLightCapturePhase.store(
                    DirectionalLightCapturePhase::failed,
                    std::memory_order_release);
                releaseWriter();
                return;
            }

            std::array<float, directionalLightCapturedFloatCount> values{};
            std::memcpy(values.data(), mapped.pData, sizeof(values));
            context->Unmap(directionalLightCaptureStagingBuffer.Get(), 0);
            for (std::size_t index = 0; index < values.size(); ++index) {
                capturedDirectionalLightBits[index].store(
                    std::bit_cast<std::uint32_t>(values[index]),
                    std::memory_order_relaxed);
            }
            directionalLightCaptureValid.store(
                validDirectionalLightConstantCapture(values),
                std::memory_order_relaxed);
            directionalLightCaptureResult.store(
                static_cast<std::uint32_t>(S_OK),
                std::memory_order_relaxed);
            directionalLightCapturePhase.store(
                DirectionalLightCapturePhase::complete,
                std::memory_order_release);
            releaseWriter();
        }

        struct DFLightContextBindingState
        {
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> depthView;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shadowView;
            Microsoft::WRL::ComPtr<ID3D11SamplerState> comparisonSampler;
            // The verified registry below owns this object for process
            // lifetime. This is only the current pipeline identity.
            ID3D11PixelShader* pixelShader{};
            bool packetQualifiedForCurrentShader{};
        };

        std::array<DFLightContextBindingState, maximumDFLightBindingContexts>
            dFLightContextBindings{};
        std::atomic_flag dFLightContextBindingWriter = ATOMIC_FLAG_INIT;
        // Identity-only hot-path witness. The game owns the immediate context
        // for process lifetime; this pointer is never dereferenced here.
        std::atomic<ID3D11DeviceContext*>
            qualifiedImmediateDFLightDrawContext{};
        std::array<Microsoft::WRL::ComPtr<ID3D11PixelShader>,
            maximumVerifiedVrDFLightPixelShaders>
            verifiedVrDFLightPixelShaderOwners{};
        std::array<std::atomic<ID3D11PixelShader*>,
            maximumVerifiedVrDFLightPixelShaders>
            verifiedVrDFLightPixelShaders{};
        std::mutex verifiedVrDFLightPixelShaderMutex;
        std::atomic_bool verifiedVrDFLightPixelShaderCapacityReported{};

        [[nodiscard]] bool matchesVerifiedVrDFLightPixelShader(
            const void* bytecode,
            std::size_t bytecodeLength) noexcept
        {
            return bytecode &&
                bytecodeLength ==
                    verifiedVrDFLightPixelShaderBytecodeSize &&
                std::memcmp(bytecode, "DXBC", 4) == 0 &&
                std::memcmp(
                    static_cast<const std::byte*>(bytecode) + 4,
                    verifiedVrDFLightPixelShaderChecksum.data(),
                    verifiedVrDFLightPixelShaderChecksum.size()) == 0;
        }

        [[nodiscard]] bool findVerifiedVrDFLightPixelShader(
            ID3D11PixelShader* shader,
            std::size_t& registryIndex) noexcept
        {
            registryIndex = invalidVerifiedVrDFLightPixelShaderIndex;
            if (!shader) {
                return false;
            }
            for (std::size_t index = 0;
                 index < verifiedVrDFLightPixelShaders.size();
                 ++index) {
                const auto* const observed =
                    verifiedVrDFLightPixelShaders[index].load(
                        std::memory_order_acquire);
                if (observed == shader) {
                    registryIndex = index;
                    return true;
                }
            }
            return false;
        }

        DWORD WINAPI reportFirstGpuBinding(void*) noexcept
        {
            const auto shader = firstGpuBoundPixelShader.load(
                std::memory_order_acquire);
            std::array<std::uint32_t, 4> checksumWords{};
            for (std::size_t index = 0;
                 index < checksumWords.size();
                 ++index) {
                checksumWords[index] =
                    firstGpuBoundPixelShaderChecksumWords[index].load(
                        std::memory_order_relaxed);
            }
            logging::info(
                "First qualified DFLight GPU packet verified VR shader: object=0x{:X}, registryIndex={}, bytecodeSize={}, checksumWords=[{:08X},{:08X},{:08X},{:08X}], verified={}.",
                shader,
                firstGpuBoundPixelShaderRegistryIndex.load(
                    std::memory_order_relaxed),
                firstGpuBoundPixelShaderBytecodeLength.load(
                    std::memory_order_relaxed),
                checksumWords[0],
                checksumWords[1],
                checksumWords[2],
                checksumWords[3],
                firstGpuBoundPixelShaderVerified.load(
                    std::memory_order_relaxed));
            firstGpuBindingReportCompleted.store(
                true,
                std::memory_order_release);
            return 0;
        }

        void queueFirstGpuBindingReport() noexcept
        {
            bool expected = false;
            if (!firstGpuBindingReportQueued.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel,
                    std::memory_order_relaxed)) {
                return;
            }
            if (!QueueUserWorkItem(
                    reportFirstGpuBinding,
                    nullptr,
                    WT_EXECUTEDEFAULT)) {
                firstGpuBindingReportQueueFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
                firstGpuBindingReportQueued.store(
                    false,
                    std::memory_order_release);
            }
        }

        [[nodiscard]] DFLightContextBindingState* contextBindingStateFor(
            ID3D11DeviceContext* context) noexcept
        {
            DFLightContextBindingState* empty{};
            for (auto& state : dFLightContextBindings) {
                if (state.context.Get() == context) {
                    return std::addressof(state);
                }
                if (!empty && !state.context) {
                    empty = std::addressof(state);
                }
            }
            if (empty) {
                empty->context = context;
            }
            return empty;
        }

        [[nodiscard]] bool publishDFLightGpuBinding(
            ID3D11DeviceContext* context,
            ID3D11PixelShader* pixelShader,
            ID3D11ShaderResourceView* depthView,
            ID3D11ShaderResourceView* shadowView,
            ID3D11SamplerState* comparisonSampler) noexcept
        {
            std::size_t shaderRegistryIndex{
                invalidVerifiedVrDFLightPixelShaderIndex
            };
            if (!context ||
                !findVerifiedVrDFLightPixelShader(
                    pixelShader,
                    shaderRegistryIndex) ||
                !depthView || !shadowView || !comparisonSampler) {
                return false;
            }
            std::size_t depthIndex{ invalidQualifiedDepthResourceIndex };
            std::size_t shadowIndex{ invalidQualifiedShadowResourceIndex };
            if (!selectQualifiedDepthResource(depthView, depthIndex) ||
                !selectQualifiedShadowResource(shadowView, shadowIndex)) {
                return false;
            }

            D3D11_SAMPLER_DESC comparisonDescription{};
            comparisonSampler->GetDesc(&comparisonDescription);
            std::size_t comparisonSamplerIndex{
                invalidQualifiedComparisonSamplerIndex
            };
            if (!retainQualifiedComparisonSampler(
                    comparisonSampler,
                    comparisonDescription,
                    comparisonSamplerIndex)) {
                return false;
            }

            Microsoft::WRL::ComPtr<ID3D11Buffer> nativeDFLightConstantBuffer;
            Microsoft::WRL::ComPtr<ID3D11Buffer> nativeStereoConstantBuffer;
            Microsoft::WRL::ComPtr<ID3D11Buffer> nativeCameraConstantBuffer;
            ID3D11Buffer* acquiredDFLightConstantBuffer{};
            ID3D11Buffer* acquiredStereoConstantBuffer{};
            ID3D11Buffer* acquiredCameraConstantBuffer{};
            context->PSGetConstantBuffers(
                nativeDFLightConstantBufferSlot,
                1,
                &acquiredDFLightConstantBuffer);
            context->PSGetConstantBuffers(
                nativeDFLightStereoConstantBufferSlot,
                1,
                &acquiredStereoConstantBuffer);
            context->PSGetConstantBuffers(
                nativeDFLightCameraConstantBufferSlot,
                1,
                &acquiredCameraConstantBuffer);
            nativeDFLightConstantBuffer.Attach(acquiredDFLightConstantBuffer);
            nativeStereoConstantBuffer.Attach(acquiredStereoConstantBuffer);
            nativeCameraConstantBuffer.Attach(acquiredCameraConstantBuffer);
            if (!nativeDFLightConstantBuffer ||
                !nativeStereoConstantBuffer ||
                !nativeCameraConstantBuffer) {
                return false;
            }
            D3D11_BUFFER_DESC nativeDFLightDescription{};
            D3D11_BUFFER_DESC nativeStereoDescription{};
            D3D11_BUFFER_DESC nativeCameraDescription{};
            nativeDFLightConstantBuffer->GetDesc(&nativeDFLightDescription);
            nativeStereoConstantBuffer->GetDesc(&nativeStereoDescription);
            nativeCameraConstantBuffer->GetDesc(&nativeCameraDescription);
            if (!validNativeConstantBufferDescription(
                    nativeDFLightDescription,
                    nativeDFLightConstantBufferBytes) ||
                !validNativeConstantBufferDescription(
                    nativeStereoDescription,
                    nativeDFLightStereoConstantBufferBytes) ||
                !validNativeConstantBufferDescription(
                    nativeCameraDescription,
                    nativeDFLightCameraConstantBufferBytes)) {
                return false;
            }
            advanceDirectionalLightConstantCapture(
                context,
                nativeDFLightConstantBuffer.Get(),
                nativeDFLightDescription);

            if (gpuBindingWriter.test_and_set(std::memory_order_acquire)) {
                gpuBindingContendedPublications.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return false;
            }
            std::size_t nativeDFLightConstantBufferIndex{
                invalidQualifiedNativeConstantBufferIndex
            };
            std::size_t nativeStereoConstantBufferIndex{
                invalidQualifiedNativeConstantBufferIndex
            };
            std::size_t nativeCameraConstantBufferIndex{
                invalidQualifiedNativeConstantBufferIndex
            };
            if (!retainQualifiedNativeConstantBuffer(
                    nativeDFLightConstantBuffer.Get(),
                    nativeDFLightDescription,
                    qualifiedNativeDFLightConstantBufferOwners,
                    qualifiedNativeDFLightConstantBufferDescriptions,
                    qualifiedNativeDFLightConstantBufferCount,
                    nativeDFLightConstantBufferIndex) ||
                !retainQualifiedNativeConstantBuffer(
                    nativeStereoConstantBuffer.Get(),
                    nativeStereoDescription,
                    qualifiedNativeStereoConstantBufferOwners,
                    qualifiedNativeStereoConstantBufferDescriptions,
                    qualifiedNativeStereoConstantBufferCount,
                    nativeStereoConstantBufferIndex) ||
                !retainQualifiedNativeConstantBuffer(
                    nativeCameraConstantBuffer.Get(),
                    nativeCameraDescription,
                    qualifiedNativeCameraConstantBufferOwners,
                    qualifiedNativeCameraConstantBufferDescriptions,
                    qualifiedNativeCameraConstantBufferCount,
                    nativeCameraConstantBufferIndex)) {
                gpuBindingWriter.clear(std::memory_order_release);
                return false;
            }

            gpuBindingSequence.fetch_add(1, std::memory_order_acq_rel);
            gpuBoundContext.store(
                reinterpret_cast<std::uintptr_t>(context),
                std::memory_order_relaxed);
            gpuBoundPixelShader.store(
                reinterpret_cast<std::uintptr_t>(pixelShader),
                std::memory_order_relaxed);
            gpuBoundPixelShaderRegistryIndex.store(
                shaderRegistryIndex,
                std::memory_order_relaxed);
            gpuBoundPixelShaderBytecodeLength.store(
                verifiedVrDFLightPixelShaderBytecodeSize,
                std::memory_order_relaxed);
            for (std::size_t index = 0;
                 index < verifiedVrDFLightPixelShaderChecksumWords.size();
                 ++index) {
                gpuBoundPixelShaderChecksumWords[index].store(
                    verifiedVrDFLightPixelShaderChecksumWords[index],
                    std::memory_order_relaxed);
            }
            gpuBoundPixelShaderVerified.store(
                true,
                std::memory_order_relaxed);
            gpuBoundDepthView.store(
                reinterpret_cast<std::uintptr_t>(depthView),
                std::memory_order_relaxed);
            gpuBoundShadowView.store(
                reinterpret_cast<std::uintptr_t>(shadowView),
                std::memory_order_relaxed);
            gpuBoundDepthResourceIndex.store(
                depthIndex,
                std::memory_order_relaxed);
            gpuBoundShadowResourceIndex.store(
                shadowIndex,
                std::memory_order_relaxed);
            gpuBoundComparisonSamplerIndex.store(
                comparisonSamplerIndex,
                std::memory_order_relaxed);
            gpuBoundNativeDFLightConstantBufferIndex.store(
                nativeDFLightConstantBufferIndex,
                std::memory_order_relaxed);
            gpuBoundNativeStereoConstantBufferIndex.store(
                nativeStereoConstantBufferIndex,
                std::memory_order_relaxed);
            gpuBoundNativeCameraConstantBufferIndex.store(
                nativeCameraConstantBufferIndex,
                std::memory_order_relaxed);
            gpuBindingSequence.fetch_add(1, std::memory_order_release);
            const auto isFirstBinding =
                gpuQualifiedBindingPairs.fetch_add(
                    1,
                    std::memory_order_release) == 0;
            if (isFirstBinding) {
                firstGpuBoundPixelShaderRegistryIndex.store(
                    shaderRegistryIndex,
                    std::memory_order_relaxed);
                firstGpuBoundPixelShaderBytecodeLength.store(
                    verifiedVrDFLightPixelShaderBytecodeSize,
                    std::memory_order_relaxed);
                for (std::size_t index = 0;
                     index <
                         verifiedVrDFLightPixelShaderChecksumWords.size();
                     ++index) {
                    firstGpuBoundPixelShaderChecksumWords[index].store(
                        verifiedVrDFLightPixelShaderChecksumWords[index],
                        std::memory_order_relaxed);
                }
                firstGpuBoundPixelShaderVerified.store(
                    true,
                    std::memory_order_relaxed);
                firstGpuBoundPixelShader.store(
                    reinterpret_cast<std::uintptr_t>(pixelShader),
                    std::memory_order_release);
            }
            gpuBindingWriter.clear(std::memory_order_release);
            if (isFirstBinding) {
                queueFirstGpuBindingReport();
            }
            return true;
        }

        [[nodiscard]] bool createConstantSnapshotBuffer(
            ID3D11Device* device,
            const D3D11_BUFFER_DESC& sourceDescription,
            Microsoft::WRL::ComPtr<ID3D11Buffer>& output) noexcept
        {
            if (!device || sourceDescription.ByteWidth == 0) {
                return false;
            }
            auto description = sourceDescription;
            description.Usage = D3D11_USAGE_DEFAULT;
            description.BindFlags = D3D11_BIND_CONSTANT_BUFFER;
            description.CPUAccessFlags = 0;
            description.MiscFlags = 0;
            description.StructureByteStride = 0;
            ID3D11Buffer* created{};
            const auto result = device->CreateBuffer(
                &description,
                nullptr,
                &created);
            output.Attach(created);
            return SUCCEEDED(result) && output;
        }

        void captureDFLightConstantSnapshots(
            ID3D11DeviceContext* context) noexcept
        {
            if (!context ||
                context->GetType() != D3D11_DEVICE_CONTEXT_IMMEDIATE) {
                return;
            }
            if (gpuConstantSnapshotWriter.test_and_set(
                    std::memory_order_acquire)) {
                gpuConstantSnapshotContentions.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            bool captured{};
            do {
                DFLightGpuBindingSnapshot binding;
                if (!readGpuBindingSnapshot(binding) ||
                    binding.context !=
                        reinterpret_cast<std::uintptr_t>(context)) {
                    break;
                }

                Microsoft::WRL::ComPtr<ID3D11PixelShader> pixelShader;
                Microsoft::WRL::ComPtr<ID3D11Buffer> dFLightConstants;
                Microsoft::WRL::ComPtr<ID3D11Buffer> stereoConstants;
                Microsoft::WRL::ComPtr<ID3D11Buffer> cameraConstants;
                ID3D11PixelShader* acquiredPixelShader{};
                context->PSGetShader(
                    &acquiredPixelShader,
                    nullptr,
                    nullptr);
                pixelShader.Attach(acquiredPixelShader);
                context->PSGetConstantBuffers(
                    nativeDFLightConstantBufferSlot,
                    1,
                    dFLightConstants.GetAddressOf());
                context->PSGetConstantBuffers(
                    nativeDFLightStereoConstantBufferSlot,
                    1,
                    stereoConstants.GetAddressOf());
                context->PSGetConstantBuffers(
                    nativeDFLightCameraConstantBufferSlot,
                    1,
                    cameraConstants.GetAddressOf());
                if (reinterpret_cast<std::uintptr_t>(pixelShader.Get()) !=
                        binding.pixelShader ||
                    reinterpret_cast<std::uintptr_t>(
                        dFLightConstants.Get()) !=
                        binding.nativeDFLightConstantBuffer ||
                    reinterpret_cast<std::uintptr_t>(
                        stereoConstants.Get()) !=
                        binding.nativeStereoConstantBuffer ||
                    reinterpret_cast<std::uintptr_t>(
                        cameraConstants.Get()) !=
                        binding.nativeCameraConstantBuffer) {
                    break;
                }

                D3D11_BUFFER_DESC dFLightDescription{};
                D3D11_BUFFER_DESC stereoDescription{};
                D3D11_BUFFER_DESC cameraDescription{};
                dFLightConstants->GetDesc(&dFLightDescription);
                stereoConstants->GetDesc(&stereoDescription);
                cameraConstants->GetDesc(&cameraDescription);
                if (!validNativeConstantBufferDescription(
                        dFLightDescription,
                        nativeDFLightConstantBufferBytes) ||
                    !validNativeConstantBufferDescription(
                        stereoDescription,
                        nativeDFLightStereoConstantBufferBytes) ||
                    !validNativeConstantBufferDescription(
                        cameraDescription,
                        nativeDFLightCameraConstantBufferBytes)) {
                    break;
                }

                if (!gpuDFLightConstantSnapshotOwner ||
                    !gpuStereoConstantSnapshotOwner ||
                    !gpuCameraConstantSnapshotOwner) {
                    if (gpuDFLightConstantSnapshotOwner ||
                        gpuStereoConstantSnapshotOwner ||
                        gpuCameraConstantSnapshotOwner) {
                        break;
                    }
                    Microsoft::WRL::ComPtr<ID3D11Device> device;
                    context->GetDevice(device.GetAddressOf());
                    Microsoft::WRL::ComPtr<ID3D11Buffer> nextDFLight;
                    Microsoft::WRL::ComPtr<ID3D11Buffer> nextStereo;
                    Microsoft::WRL::ComPtr<ID3D11Buffer> nextCamera;
                    if (!createConstantSnapshotBuffer(
                            device.Get(),
                            dFLightDescription,
                            nextDFLight) ||
                        !createConstantSnapshotBuffer(
                            device.Get(),
                            stereoDescription,
                            nextStereo) ||
                        !createConstantSnapshotBuffer(
                            device.Get(),
                            cameraDescription,
                            nextCamera)) {
                        break;
                    }
                    gpuDFLightConstantSnapshotOwner =
                        std::move(nextDFLight);
                    gpuStereoConstantSnapshotOwner =
                        std::move(nextStereo);
                    gpuCameraConstantSnapshotOwner =
                        std::move(nextCamera);
                    gpuDFLightConstantSnapshot.store(
                        gpuDFLightConstantSnapshotOwner.Get(),
                        std::memory_order_release);
                    gpuStereoConstantSnapshot.store(
                        gpuStereoConstantSnapshotOwner.Get(),
                        std::memory_order_release);
                    gpuCameraConstantSnapshot.store(
                        gpuCameraConstantSnapshotOwner.Get(),
                        std::memory_order_release);
                } else {
                    D3D11_BUFFER_DESC snapshotDFLightDescription{};
                    D3D11_BUFFER_DESC snapshotStereoDescription{};
                    D3D11_BUFFER_DESC snapshotCameraDescription{};
                    gpuDFLightConstantSnapshotOwner->GetDesc(
                        &snapshotDFLightDescription);
                    gpuStereoConstantSnapshotOwner->GetDesc(
                        &snapshotStereoDescription);
                    gpuCameraConstantSnapshotOwner->GetDesc(
                        &snapshotCameraDescription);
                    if (snapshotDFLightDescription.ByteWidth !=
                            dFLightDescription.ByteWidth ||
                        snapshotStereoDescription.ByteWidth !=
                            stereoDescription.ByteWidth ||
                        snapshotCameraDescription.ByteWidth !=
                            cameraDescription.ByteWidth) {
                        break;
                    }
                }

                context->CopyResource(
                    gpuDFLightConstantSnapshotOwner.Get(),
                    dFLightConstants.Get());
                context->CopyResource(
                    gpuStereoConstantSnapshotOwner.Get(),
                    stereoConstants.Get());
                context->CopyResource(
                    gpuCameraConstantSnapshotOwner.Get(),
                    cameraConstants.Get());
                gpuConstantSnapshotBindingId.store(
                    binding.bindingId,
                    std::memory_order_release);
                gpuConstantSnapshotCopies.fetch_add(
                    1,
                    std::memory_order_relaxed);
                captured = true;
            } while (false);
            if (!captured) {
                gpuConstantSnapshotFailures.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            gpuConstantSnapshotWriter.clear(std::memory_order_release);
        }

        [[nodiscard]] bool publishDFLightPacketShadowBinding(
            ID3D11DeviceContext* context,
            const DFLightContextBindingState& state) noexcept
        {
            if (!context || !state.shadowView || !state.comparisonSampler) {
                return false;
            }
            std::size_t shadowResourceIndex{
                invalidQualifiedShadowResourceIndex
            };
            if (!selectQualifiedShadowResource(
                    state.shadowView.Get(),
                    shadowResourceIndex)) {
                return false;
            }

            D3D11_SAMPLER_DESC description{};
            state.comparisonSampler->GetDesc(&description);
            std::size_t comparisonSamplerIndex{
                invalidQualifiedComparisonSamplerIndex
            };
            if (!retainQualifiedComparisonSampler(
                    state.comparisonSampler.Get(),
                    description,
                    comparisonSamplerIndex)) {
                return false;
            }

            packetShadowBindingSequence.fetch_add(
                1,
                std::memory_order_acq_rel);
            packetShadowBindingContext.store(
                reinterpret_cast<std::uintptr_t>(context),
                std::memory_order_relaxed);
            packetShadowBindingResourceIndex.store(
                shadowResourceIndex,
                std::memory_order_relaxed);
            packetShadowBindingSamplerIndex.store(
                comparisonSamplerIndex,
                std::memory_order_relaxed);
            packetShadowBindingSequence.fetch_add(
                1,
                std::memory_order_release);
            return true;
        }
    }

    void observeDFLightPixelShaderResourceBinding(
        ID3D11DeviceContext* context,
        std::uint32_t startSlot,
        std::uint32_t viewCount,
        ID3D11ShaderResourceView* const* views) noexcept
    {
        gpuBindingObservations.fetch_add(1, std::memory_order_relaxed);
        if (!context || !views || viewCount == 0 ||
            startSlot > nativeDFLightDepthSlot ||
            viewCount > std::numeric_limits<std::uint32_t>::max() - startSlot) {
            return;
        }
        const auto endSlot = startSlot + viewCount;
        if (endSlot <= nativeDFLightShadowSlot) {
            return;
        }

        if (dFLightContextBindingWriter.test_and_set(
                std::memory_order_acquire)) {
            gpuBindingContendedPublications.fetch_add(
                1,
                std::memory_order_relaxed);
            return;
        }
        auto* const state = contextBindingStateFor(context);
        if (state) {
            auto* const depthView =
                views[nativeDFLightDepthSlot - startSlot];
            auto* const shadowView =
                views[nativeDFLightShadowSlot - startSlot];
            if (state->depthView.Get() != depthView) {
                state->depthView = depthView;
            }
            if (state->shadowView.Get() != shadowView) {
                state->shadowView = shadowView;
            }
            (void)publishDFLightPacketShadowBinding(context, *state);
            state->packetQualifiedForCurrentShader =
                publishDFLightGpuBinding(
                    context,
                    state->pixelShader,
                    state->depthView.Get(),
                    state->shadowView.Get(),
                    state->comparisonSampler.Get()) ||
                state->packetQualifiedForCurrentShader;
            if (state->packetQualifiedForCurrentShader &&
                context->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) {
                qualifiedImmediateDFLightDrawContext.store(
                    context,
                    std::memory_order_release);
            }
        }
        dFLightContextBindingWriter.clear(std::memory_order_release);
    }

    void observeDFLightPixelShaderSamplerBinding(
        ID3D11DeviceContext* context,
        std::uint32_t startSlot,
        std::uint32_t samplerCount,
        ID3D11SamplerState* const* samplers) noexcept
    {
        gpuBindingObservations.fetch_add(1, std::memory_order_relaxed);
        if (!context || !samplers || samplerCount == 0 ||
            startSlot > nativeDFLightShadowSlot ||
            samplerCount >
                std::numeric_limits<std::uint32_t>::max() - startSlot) {
            return;
        }
        const auto endSlot = startSlot + samplerCount;
        if (endSlot <= nativeDFLightShadowSlot) {
            return;
        }

        if (dFLightContextBindingWriter.test_and_set(
                std::memory_order_acquire)) {
            gpuBindingContendedPublications.fetch_add(
                1,
                std::memory_order_relaxed);
            return;
        }
        auto* const state = contextBindingStateFor(context);
        if (state) {
            auto* const comparisonSampler =
                samplers[nativeDFLightShadowSlot - startSlot];
            if (state->comparisonSampler.Get() != comparisonSampler) {
                state->comparisonSampler = comparisonSampler;
            }
            (void)publishDFLightPacketShadowBinding(context, *state);
            state->packetQualifiedForCurrentShader =
                publishDFLightGpuBinding(
                    context,
                    state->pixelShader,
                    state->depthView.Get(),
                    state->shadowView.Get(),
                    state->comparisonSampler.Get()) ||
                state->packetQualifiedForCurrentShader;
            if (state->packetQualifiedForCurrentShader &&
                context->GetType() == D3D11_DEVICE_CONTEXT_IMMEDIATE) {
                qualifiedImmediateDFLightDrawContext.store(
                    context,
                    std::memory_order_release);
            }
        }
        dFLightContextBindingWriter.clear(std::memory_order_release);
    }

    void observeDFLightPixelShaderCreated(
        const void* bytecode,
        std::size_t bytecodeLength,
        ID3D11PixelShader* shader) noexcept
    {
        pixelShaderCreationObservations.fetch_add(1, std::memory_order_relaxed);
        if (!shader ||
            !matchesVerifiedVrDFLightPixelShader(
                bytecode,
                bytecodeLength)) {
            return;
        }

        verifiedVrDFLightPixelShaderCreations.fetch_add(
            1,
            std::memory_order_relaxed);
        std::scoped_lock lock(verifiedVrDFLightPixelShaderMutex);
        for (std::size_t index = 0;
             index < verifiedVrDFLightPixelShaders.size();
             ++index) {
            const auto* const observed =
                verifiedVrDFLightPixelShaders[index].load(
                    std::memory_order_relaxed);
            if (observed == shader) {
                return;
            }
            if (!observed) {
                verifiedVrDFLightPixelShaderOwners[index] = shader;
                verifiedVrDFLightPixelShaders[index].store(
                    shader,
                    std::memory_order_release);
                logging::info(
                    "Captured the archive- and runtime-verified FO4VR DFLight pixel shader: object={}, bytecodeSize={}, checksumWords=[{:08X},{:08X},{:08X},{:08X}], registryIndex={}.",
                    static_cast<void*>(shader),
                    bytecodeLength,
                    verifiedVrDFLightPixelShaderChecksumWords[0],
                    verifiedVrDFLightPixelShaderChecksumWords[1],
                    verifiedVrDFLightPixelShaderChecksumWords[2],
                    verifiedVrDFLightPixelShaderChecksumWords[3],
                    index);
                return;
            }
        }
        if (!verifiedVrDFLightPixelShaderCapacityReported.exchange(
                true,
                std::memory_order_acq_rel)) {
            logging::critical(
                "Verified FO4VR DFLight pixel-shader registry capacity {} was exhausted; additional matching objects remain fail-closed.",
                verifiedVrDFLightPixelShaders.size());
        }
    }

    void observeDFLightPixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept
    {
        pixelShaderBindingObservations.fetch_add(1, std::memory_order_relaxed);
        if (!context) {
            return;
        }
        std::size_t shaderRegistryIndex{
            invalidVerifiedVrDFLightPixelShaderIndex
        };
        const auto verified = findVerifiedVrDFLightPixelShader(
            shader,
            shaderRegistryIndex);
        if (verified) {
            verifiedVrDFLightPixelShaderBindings.fetch_add(
                1,
                std::memory_order_relaxed);
        }
        // Invalidate before the fallible state-table writer acquisition. A
        // contended publication may miss this shader state, but it must never
        // leave a previous packet eligible for a later unrelated draw.
        auto* expectedContext = context;
        (void)qualifiedImmediateDFLightDrawContext.compare_exchange_strong(
            expectedContext,
            nullptr,
            std::memory_order_acq_rel,
            std::memory_order_acquire);
        if (dFLightContextBindingWriter.test_and_set(
                std::memory_order_acquire)) {
            gpuBindingContendedPublications.fetch_add(
                1,
                std::memory_order_relaxed);
            return;
        }
        auto* const state = contextBindingStateFor(context);
        if (state) {
            // A shader bind alone cannot qualify a packet: t3/t5/s5 can be
            // stale from an earlier pass. Resource or sampler publication
            // below must observe the shader that is current at that call.
            state->pixelShader = verified ? shader : nullptr;
            state->packetQualifiedForCurrentShader = false;
        }
        dFLightContextBindingWriter.clear(std::memory_order_release);
    }

    void observeDFLightDrawCompletion(
        ID3D11DeviceContext* context,
        DFLightDrawMethod method) noexcept
    {
        if (!context || qualifiedImmediateDFLightDrawContext.load(
                            std::memory_order_acquire) != context) {
            return;
        }
        captureDFLightConstantSnapshots(context);
        observeGfsdkDFLightDrawCompletion(
            context,
            static_cast<std::uint32_t>(method));
    }

    bool acquireDFLightGpuBoundShadowResource(
        DFLightGpuBindingSnapshot& binding,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output,
        Microsoft::WRL::ComPtr<ID3D11SamplerState>& comparisonSampler,
        Microsoft::WRL::ComPtr<ID3D11Buffer>& nativeDFLightConstantBuffer,
        Microsoft::WRL::ComPtr<ID3D11Buffer>& nativeStereoConstantBuffer,
        Microsoft::WRL::ComPtr<ID3D11Buffer>& nativeCameraConstantBuffer) noexcept
    {
        binding = {};
        output.Reset();
        comparisonSampler.Reset();
        nativeDFLightConstantBuffer.Reset();
        nativeStereoConstantBuffer.Reset();
        nativeCameraConstantBuffer.Reset();
        DFLightGpuBindingSnapshot snapshot;
        if (!readGpuBindingSnapshot(snapshot)) {
            return false;
        }
        if (!acquireQualifiedDFLightShadowResource(
                snapshot.qualifiedShadowResourceIndex,
                output)) {
            return false;
        }
        const auto samplerCount = qualifiedComparisonSamplerCount.load(
            std::memory_order_acquire);
        if (snapshot.qualifiedComparisonSamplerIndex >= samplerCount ||
            snapshot.qualifiedComparisonSamplerIndex >=
                maximumQualifiedComparisonSamplers) {
            output.Reset();
            return false;
        }
        comparisonSampler = qualifiedComparisonSamplerOwners[
            snapshot.qualifiedComparisonSamplerIndex];
        if (!comparisonSampler) {
            output.Reset();
            return false;
        }
        if (!snapshot.constantSnapshotsReady ||
            snapshot.constantSnapshotBindingId != snapshot.bindingId) {
            output.Reset();
            comparisonSampler.Reset();
            return false;
        }
        nativeDFLightConstantBuffer = reinterpret_cast<ID3D11Buffer*>(
            snapshot.dFLightConstantSnapshot);
        nativeStereoConstantBuffer = reinterpret_cast<ID3D11Buffer*>(
            snapshot.stereoConstantSnapshot);
        nativeCameraConstantBuffer = reinterpret_cast<ID3D11Buffer*>(
            snapshot.cameraConstantSnapshot);
        if (!nativeDFLightConstantBuffer ||
            !nativeStereoConstantBuffer ||
            !nativeCameraConstantBuffer) {
            output.Reset();
            comparisonSampler.Reset();
            nativeDFLightConstantBuffer.Reset();
            nativeStereoConstantBuffer.Reset();
            nativeCameraConstantBuffer.Reset();
            return false;
        }
        binding = snapshot;
        return true;
    }

    bool acquireDFLightPacketShadowBinding(
        DFLightPacketShadowBindingSnapshot& binding,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output,
        Microsoft::WRL::ComPtr<ID3D11SamplerState>& comparisonSampler)
        noexcept
    {
        binding = {};
        output.Reset();
        comparisonSampler.Reset();
        for (std::size_t attempt = 0; attempt < 4; ++attempt) {
            const auto before = packetShadowBindingSequence.load(
                std::memory_order_acquire);
            if (before == 0 || (before & 1u) != 0) {
                continue;
            }
            const auto context = packetShadowBindingContext.load(
                std::memory_order_relaxed);
            const auto shadowIndex = packetShadowBindingResourceIndex.load(
                std::memory_order_relaxed);
            const auto samplerIndex = packetShadowBindingSamplerIndex.load(
                std::memory_order_relaxed);
            const auto after = packetShadowBindingSequence.load(
                std::memory_order_acquire);
            if (before != after || (after & 1u) != 0) {
                continue;
            }

            const auto shadowCount = qualifiedShadowResourceCount.load(
                std::memory_order_acquire);
            const auto samplerCount = qualifiedComparisonSamplerCount.load(
                std::memory_order_acquire);
            if (shadowIndex >= shadowCount ||
                shadowIndex >= maximumQualifiedShadowResources ||
                samplerIndex >= samplerCount ||
                samplerIndex >= maximumQualifiedComparisonSamplers) {
                return false;
            }
            output = qualifiedShadowResourceOwners[shadowIndex];
            comparisonSampler =
                qualifiedComparisonSamplerOwners[samplerIndex];
            if (!output || !comparisonSampler) {
                output.Reset();
                comparisonSampler.Reset();
                return false;
            }

            const auto& description =
                qualifiedComparisonSamplerDescriptions[samplerIndex];
            binding.stable = true;
            binding.bindingId = after >> 1;
            binding.context = context;
            binding.shadowView = reinterpret_cast<std::uintptr_t>(
                output.Get());
            binding.comparisonSampler = reinterpret_cast<std::uintptr_t>(
                comparisonSampler.Get());
            binding.qualifiedShadowResourceIndex = shadowIndex;
            binding.qualifiedComparisonSamplerIndex = samplerIndex;
            binding.comparisonSamplerFilter =
                static_cast<std::uint32_t>(description.Filter);
            binding.comparisonSamplerAddressU =
                static_cast<std::uint32_t>(description.AddressU);
            binding.comparisonSamplerAddressV =
                static_cast<std::uint32_t>(description.AddressV);
            binding.comparisonSamplerAddressW =
                static_cast<std::uint32_t>(description.AddressW);
            binding.comparisonFunction = static_cast<std::uint32_t>(
                description.ComparisonFunc);
            return true;
        }
        return false;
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
            output.qualifiedShadowResourceIndex =
                capturedQualifiedShadowResourceIndex.load(
                    std::memory_order_relaxed);
            output.cascadeBlendDepth[0] = std::bit_cast<float>(
                capturedSplitBlend[0].load(std::memory_order_relaxed));
            output.cascadeBlendDepth[1] = std::bit_cast<float>(
                capturedSplitBlend[1].load(std::memory_order_relaxed));
            output.shadowTexelScale = std::bit_cast<float>(
                capturedShadowFilter[2].load(std::memory_order_relaxed));
            for (std::size_t cascade = 0;
                 cascade < activeShadowCascadeCount;
                 ++cascade) {
                output.cascadeDepthRange[cascade][0] = std::bit_cast<float>(
                    capturedProjection[cascade * 4 + 2].load(
                        std::memory_order_relaxed));
                output.cascadeDepthRange[cascade][1] = std::bit_cast<float>(
                    capturedProjection[cascade * 4 + 3].load(
                        std::memory_order_relaxed));
            }
            for (std::size_t index = 0;
                 index < nativeScaleFloatCount;
                 ++index) {
                output.viewportScale[index] = std::bit_cast<float>(
                    capturedViewportScale[index].load(
                        std::memory_order_relaxed));
                output.depthUvScale[index] = std::bit_cast<float>(
                    capturedDepthUvScale[index].load(
                        std::memory_order_relaxed));
            }
            for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                for (std::size_t component = 0;
                     component < originComponentCount;
                     ++component) {
                    const auto index = eye * originComponentCount + component;
                    output.origin[eye][component] = std::bit_cast<float>(
                        capturedOriginBits[index].load(
                            std::memory_order_relaxed));
                }
                output.origin[eye][3] = 0.0f;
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
            readPublishedInlineProducerInputs(output.producer);
            for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                for (std::size_t component = 0; component < 16; ++component) {
                    const auto index = eye * 16 + component;
                    output.reconstructionCamera.inverseComposite[eye][component] =
                        std::bit_cast<float>(
                            capturedReconstructionInverseBits[index].load(
                                std::memory_order_relaxed));
                }
                for (std::size_t component = 0; component < 4; ++component) {
                    const auto index = eye * 4 + component;
                    output.reconstructionCamera.origin[eye][component] =
                        std::bit_cast<float>(
                            capturedReconstructionOriginBits[index].load(
                                std::memory_order_relaxed));
                }
                output.reconstructionCamera.determinant[eye] =
                    std::bit_cast<float>(
                        capturedReconstructionDeterminantBits[eye].load(
                            std::memory_order_relaxed));
            }
            for (std::size_t component = 0;
                 component < stereoPrimaryInverseFloatCount;
                 ++component) {
                output.reconstructionCamera.inversePrimary[component] =
                    std::bit_cast<float>(
                        capturedReconstructionPrimaryInverseBits[component]
                            .load(std::memory_order_relaxed));
            }

            const auto after = captureSequence.load(std::memory_order_acquire);
            if (before == after && (after & 1u) == 0) {
                output.captureId = after >> 1;
                output.originValid = true;
                output.nativeViewportValid =
                    validNativeScale(output.viewportScale) &&
                    validNativeScale(output.depthUvScale);
                output.nativeShadowFilterValid =
                    std::isfinite(output.cascadeBlendDepth[0]) &&
                    std::isfinite(output.cascadeBlendDepth[1]) &&
                    output.cascadeBlendDepth[0] >= 0.0f &&
                    output.cascadeBlendDepth[0] <
                        output.cascadeBlendDepth[1] &&
                    output.cascadeBlendDepth[1] <= 1.0f &&
                    std::isfinite(output.shadowTexelScale) &&
                    output.shadowTexelScale > 0.0f &&
                    output.shadowTexelScale <= maximumShadowTexelScale &&
                    output.cascadeDepthRange[0][0] <
                        output.cascadeDepthRange[0][1] &&
                    output.cascadeDepthRange[1][0] <
                        output.cascadeDepthRange[1][1];
                output.reconstructionCamera.valid = true;
                output.stable =
                    output.originValid &&
                    output.nativeViewportValid &&
                    output.nativeShadowFilterValid &&
                    output.reconstructionCamera.valid &&
                    output.qualifiedShadowResourceIndex <
                        maximumQualifiedShadowResources &&
                    output.qualifiedShadowResourceIndex <
                        qualifiedShadowResourceCount.load(
                            std::memory_order_acquire) &&
                    (output.matrixFiniteMask & activeCascadeMatrixMask) ==
                        activeCascadeMatrixMask &&
                    (output.matrixNonZeroMask & activeCascadeMatrixMask) ==
                        activeCascadeMatrixMask;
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
            "DFLight shadow snapshot [{}]: installed={}, owned=[all={},techniqueVtable={},t3Call={},t5Call={}], identity=[technique={},t3Call={},t5Call={},protectionRestored={}], stable={}, invocations={}, directional={}, captures={}, rejected={}, resourcePairingFailures={}, contended={}, activeResourceEntry=0x{:X}, reportQueued={}, reportCompleted={}, reportQueueFailures={}, descriptor=0x{:08X}, metadata=0x{:X}, constantGroup=0x{:X}, staging=0x{:X}, locations=[splitBlend={},splitDistances={},matrices={},projection={},filter={}], valid=[{},{},{},{}], splitBlend=[{},{},{},{}], splitDistances=[{},{},{},{}], projection=[{},{},{},{}]/[{},{},{},{}], filter=[{},{},{},{}].",
            trigger ? trigger : "unknown",
            snapshot.installed,
            snapshot.techniqueVtableOwned &&
                snapshot.depthBindingCallOwned &&
                snapshot.bindingCallOwned,
            snapshot.techniqueVtableOwned,
            snapshot.depthBindingCallOwned,
            snapshot.bindingCallOwned,
            snapshot.identityVerified,
            snapshot.depthBindingIdentityVerified,
            snapshot.bindingIdentityVerified,
            snapshot.protectionRestored,
            snapshot.captureStable,
            snapshot.invocations,
            snapshot.directionalInvocations,
            snapshot.successfulCaptures,
            snapshot.rejectedCaptures,
            snapshot.resourcePairingFailures,
            snapshot.contendedCaptures,
            activeShadowResourceEntry.load(std::memory_order_acquire),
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
            static_cast<std::uint32_t>(snapshot.shadowFilterLocation),
            snapshot.splitBlendValid,
            snapshot.splitDistancesValid,
            snapshot.projectionValid,
            snapshot.shadowFilterValid,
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
            snapshot.projection[3],
            snapshot.projection[4],
            snapshot.projection[5],
            snapshot.projection[6],
            snapshot.projection[7],
            snapshot.shadowFilter[0],
            snapshot.shadowFilter[1],
            snapshot.shadowFilter[2],
            snapshot.shadowFilter[3]);
        logging::info(
            "DFLight native viewport [{}]: locations=[viewport={},depthUv={}], valid=[{},{}], viewportScale=[{},{}], depthUvScale=[{},{}].",
            trigger ? trigger : "unknown",
            static_cast<std::uint32_t>(snapshot.viewportScaleLocation),
            static_cast<std::uint32_t>(snapshot.depthUvScaleLocation),
            snapshot.viewportScaleValid,
            snapshot.depthUvScaleValid,
            snapshot.viewportScale[0],
            snapshot.viewportScale[1],
            snapshot.depthUvScale[0],
            snapshot.depthUvScale[1]);
        const auto& producer = snapshot.producer;
        logging::info(
            "DFLight inline producer [{}]: valid={}, viewProvider=0x{:X}, viewDispatch=0x{:X}, sourceVectors=[[{},{},{}],[{},{},{}]].",
            trigger ? trigger : "unknown",
            producer.valid,
            producer.viewProvider,
            producer.viewTransformDispatch,
            producer.sourceVectors[0][0],
            producer.sourceVectors[0][1],
            producer.sourceVectors[0][2],
            producer.sourceVectors[1][0],
            producer.sourceVectors[1][1],
            producer.sourceVectors[1][2]);
        logging::info(
            "DFLight inline producer base transform [{}]: rows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]].",
            trigger ? trigger : "unknown",
            producer.baseTransform[0],
            producer.baseTransform[1],
            producer.baseTransform[2],
            producer.baseTransform[3],
            producer.baseTransform[4],
            producer.baseTransform[5],
            producer.baseTransform[6],
            producer.baseTransform[7],
            producer.baseTransform[8],
            producer.baseTransform[9],
            producer.baseTransform[10],
            producer.baseTransform[11],
            producer.baseTransform[12],
            producer.baseTransform[13],
            producer.baseTransform[14],
            producer.baseTransform[15]);
        logging::info(
            "DFLight GPU binding [{}]: stable={}, bindingId={}, observations={}, qualifiedPairs={}, contended={}, verifiedShader=[created={}/{},bound={}/{},object=0x{:X},index={},bytecodeSize={},checksumWords={:08X}/{:08X}/{:08X}/{:08X},verified={}], firstReport=[queued={},completed={},queueFailures={}], context=0x{:X}, views=[t3=0x{:X},t5=0x{:X}], comparisonSampler=0x{:X}, nativeConstantBuffers=[b2=0x{:X}/{} bytes,b8=0x{:X}/{} bytes,b12=0x{:X}/{} bytes], constantSnapshots=[ready={},binding={},copies={},failures={},contentions={},b2=0x{:X},b8=0x{:X},b12=0x{:X}], qualified=[t3={},t5={},sampler={},b2={},b8={},b12={}], samplerDesc=[filter={},address={}/{}/{},comparison={}].",
            trigger ? trigger : "unknown",
            snapshot.gpuBinding.stable,
            snapshot.gpuBinding.bindingId,
            snapshot.gpuBinding.observations,
            snapshot.gpuBinding.qualifiedPairs,
            snapshot.gpuBinding.contendedPublications,
            snapshot.gpuBinding.verifiedShaderCreations,
            snapshot.gpuBinding.shaderCreationObservations,
            snapshot.gpuBinding.verifiedShaderBindings,
            snapshot.gpuBinding.shaderBindingObservations,
            snapshot.gpuBinding.pixelShader,
            snapshot.gpuBinding.pixelShaderRegistryIndex,
            snapshot.gpuBinding.pixelShaderBytecodeLength,
            snapshot.gpuBinding.pixelShaderChecksumWords[0],
            snapshot.gpuBinding.pixelShaderChecksumWords[1],
            snapshot.gpuBinding.pixelShaderChecksumWords[2],
            snapshot.gpuBinding.pixelShaderChecksumWords[3],
            snapshot.gpuBinding.pixelShaderVerified,
            firstGpuBindingReportQueued.load(std::memory_order_acquire),
            firstGpuBindingReportCompleted.load(std::memory_order_acquire),
            firstGpuBindingReportQueueFailures.load(
                std::memory_order_relaxed),
            snapshot.gpuBinding.context,
            snapshot.gpuBinding.depthView,
            snapshot.gpuBinding.shadowView,
            snapshot.gpuBinding.comparisonSampler,
            snapshot.gpuBinding.nativeDFLightConstantBuffer,
            snapshot.gpuBinding.nativeDFLightConstantBufferBytes,
            snapshot.gpuBinding.nativeStereoConstantBuffer,
            snapshot.gpuBinding.nativeStereoConstantBufferBytes,
            snapshot.gpuBinding.nativeCameraConstantBuffer,
            snapshot.gpuBinding.nativeCameraConstantBufferBytes,
            snapshot.gpuBinding.constantSnapshotsReady,
            snapshot.gpuBinding.constantSnapshotBindingId,
            snapshot.gpuBinding.constantSnapshotCopies,
            snapshot.gpuBinding.constantSnapshotFailures,
            snapshot.gpuBinding.constantSnapshotContentions,
            snapshot.gpuBinding.dFLightConstantSnapshot,
            snapshot.gpuBinding.stereoConstantSnapshot,
            snapshot.gpuBinding.cameraConstantSnapshot,
            snapshot.gpuBinding.qualifiedDepthResourceIndex,
            snapshot.gpuBinding.qualifiedShadowResourceIndex,
            snapshot.gpuBinding.qualifiedComparisonSamplerIndex,
            snapshot.gpuBinding.qualifiedNativeDFLightConstantBufferIndex,
            snapshot.gpuBinding.qualifiedNativeStereoConstantBufferIndex,
            snapshot.gpuBinding.qualifiedNativeCameraConstantBufferIndex,
            snapshot.gpuBinding.comparisonSamplerFilter,
            snapshot.gpuBinding.comparisonSamplerAddressU,
            snapshot.gpuBinding.comparisonSamplerAddressV,
            snapshot.gpuBinding.comparisonSamplerAddressW,
            snapshot.gpuBinding.comparisonFunction);
        const auto& directionalConstants =
            snapshot.gpuBinding.directionalLightConstants;
        logging::info(
            "DFLight directional constants [{}]: copyIssued={}, complete={}, failed={}, valid={}, attempts={}, pendingMaps={}, result=0x{:08X}, viewportRegister=[{},{},{},{}], eyeDirection=[[{},{},{},{}],[{},{},{},{}]], norm=[{},{}], eyeDifference={}, color=[{},{},{},{}].",
            trigger ? trigger : "unknown",
            directionalConstants.copyIssued,
            directionalConstants.complete,
            directionalConstants.failed,
            directionalConstants.valid,
            directionalConstants.attempts,
            directionalConstants.pendingMaps,
            directionalConstants.result,
            directionalConstants.viewportScale[0],
            directionalConstants.viewportScale[1],
            directionalConstants.viewportScale[2],
            directionalConstants.viewportScale[3],
            directionalConstants.direction[0][0],
            directionalConstants.direction[0][1],
            directionalConstants.direction[0][2],
            directionalConstants.direction[0][3],
            directionalConstants.direction[1][0],
            directionalConstants.direction[1][1],
            directionalConstants.direction[1][2],
            directionalConstants.direction[1][3],
            directionalConstants.directionNorm[0],
            directionalConstants.directionNorm[1],
            directionalConstants.eyeDirectionDifference,
            directionalConstants.color[0],
            directionalConstants.color[1],
            directionalConstants.color[2],
            directionalConstants.color[3]);
        const auto directionalProbeInputs =
            assembleStagedGfsdkDirectionalProbeInputs(
                directionalConstants);
        const auto& directionalLight = directionalProbeInputs.light;
        logging::info(
            "GFSDK directional LightDesc assembly [{}]: valid={}, status={}, type={}, direction=[{},{},{}], color=[{},{},{}], sourceNorm=[{},{}], eyeDifference={}, assembledNorm={}, lightToEyeDepth={}.",
            trigger ? trigger : "unknown",
            directionalLight.valid,
            gfsdkLightDescStatusName(directionalLight.status),
            directionalLight.descriptor.type,
            directionalLight.descriptor.lightDirection[0],
            directionalLight.descriptor.lightDirection[1],
            directionalLight.descriptor.lightDirection[2],
            directionalLight.descriptor.lightColor[0],
            directionalLight.descriptor.lightColor[1],
            directionalLight.descriptor.lightColor[2],
            directionalLight.sourceDirectionNorm[0],
            directionalLight.sourceDirectionNorm[1],
            directionalLight.eyeDirectionDifference,
            directionalLight.assembledDirectionNorm,
            directionalLight.descriptor.lightToEyeDepth);
        const auto& directionalPass = directionalProbeInputs.pass;
        logging::info(
            "GFSDK directional pass assembly [{}]: staged={}, valid={}, status={}, quality={}, gridDivisor={}, RenderVolume=[blend={},targetRaySize={},gridResolution={},bias={}], Apply=[upsampleQuality={},blend={}], PostProcess=[intensity={},fogLight=[{},{},{}],doFog={},ignoreSkyFog={},multiScattering={},historyFactor={},filterThreshold={}], historyRow3=[eye0=[{},{},{},{}],eye1=[{},{},{},{}]].",
            trigger ? trigger : "unknown",
            directionalProbeInputs.published,
            directionalPass.valid,
            gfsdkDirectionalPassStatusName(directionalPass.status),
            directionalPass.qualityIndex,
            directionalPass.gridDivisor,
            directionalPass.volumeBlendFactor,
            directionalPass.targetRaySize,
            directionalPass.gridResolution,
            directionalPass.shadowBias,
            directionalPass.upsampleQuality,
            directionalPass.applyBlendFactor,
            directionalPass.postProcessEyes[0].intensity,
            directionalPass.postProcessEyes[0].fogLight[0],
            directionalPass.postProcessEyes[0].fogLight[1],
            directionalPass.postProcessEyes[0].fogLight[2],
            directionalPass.postProcessEyes[0].doFog,
            directionalPass.postProcessEyes[0].ignoreSkyFog,
            directionalPass.postProcessEyes[0].multiScattering,
            directionalPass.postProcessEyes[0].historyFactor,
            directionalPass.postProcessEyes[0].filterThreshold,
            directionalPass.postProcessEyes[0].historyTransform[12],
            directionalPass.postProcessEyes[0].historyTransform[13],
            directionalPass.postProcessEyes[0].historyTransform[14],
            directionalPass.postProcessEyes[0].historyTransform[15],
            directionalPass.postProcessEyes[1].historyTransform[12],
            directionalPass.postProcessEyes[1].historyTransform[13],
            directionalPass.postProcessEyes[1].historyTransform[14],
            directionalPass.postProcessEyes[1].historyTransform[15]);
        logging::info(
            "DFLight t5 packet [{}]: stable={}, packetCallInvocations={}, attempts={}, captures={}, rejected={}, reportQueued={}, reportCompleted={}, reportQueueFailures={}, failure=[{},{}], packetBuilder=0x{:X}, slot={}, auxiliary=[{},{},{}], resourceId={}, remapped={}, resolvedEntry=0x{:X}, packetEntry=0x{:X}, packetEntryMatches={}, srv=0x{:X}, texture=0x{:X}, textureDesc=[{}x{}x{},format={},bind=0x{:X},samples={}], viewDesc=[format={},dimension={},firstSlice={},arraySize={}], contractValid={}, qualifiedIndex={}, censusMatched={}, censusIndex={}.",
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
            snapshot.qualifiedResourceIndex,
            snapshot.resourceCensusMatched,
            snapshot.resourceCensusIndex);
        const auto& depth = snapshot.nativeDepth;
        logging::info(
            "DFLight t3 packet [{}]: stable={}, owned={}, identity={}, packetCallInvocations={}, attempts={}, captures={}, rejected={}, reportQueued={}, reportCompleted={}, reportQueueFailures={}, failure=[{},{}], packetBuilder=0x{:X}, slot={}, auxiliary=[{},{},{}], resourceId={}, remapped={}, resolvedEntry=0x{:X}, packetEntry=0x{:X}, packetEntryMatches={}, srv=0x{:X}, texture=0x{:X}, textureDesc=[{}x{}x{},mips={},format={},bind=0x{:X},samples={}], viewDesc=[format={},dimension={},mostDetailedMip={},mips={}], contractValid={}, qualifiedIndex={}, activeResourceEntry=0x{:X}.",
            trigger ? trigger : "unknown",
            depth.stable,
            depth.callOwned,
            depth.identityVerified,
            depth.callInvocations,
            depth.captureAttempts,
            depth.successfulCaptures,
            depth.rejectedCaptures,
            depth.firstReportQueued,
            depth.firstReportCompleted,
            depth.firstReportQueueFailures,
            depth.failureStage,
            bindingCaptureFailureName(
                static_cast<BindingCaptureFailure>(depth.failureStage)),
            depth.packetBuilder,
            depth.bindingSlot,
            depth.auxiliary0,
            depth.auxiliary1,
            depth.auxiliary2,
            depth.resourceId,
            depth.remappedResourceIndex,
            depth.resolvedResourceEntry,
            depth.packetResourceEntry,
            depth.packetEntryMatches,
            depth.resolvedShaderResourceView,
            depth.textureIdentity,
            depth.textureWidth,
            depth.textureHeight,
            depth.textureArraySize,
            depth.textureMipLevels,
            depth.textureFormat,
            depth.textureBindFlags,
            depth.textureSampleCount,
            depth.viewFormat,
            depth.viewDimension,
            depth.viewMostDetailedMip,
            depth.viewMipLevels,
            depth.textureContractValid,
            depth.qualifiedResourceIndex,
            activeDepthResourceEntry.load(std::memory_order_acquire));
        if (!snapshot.captureStable || snapshot.successfulCaptures == 0) {
            return;
        }
        logging::info(
            "DFLight technique origins: valid={}, eye0=[{},{},{}], eye1=[{},{},{}].",
            snapshot.originValid,
            snapshot.origin[0][0],
            snapshot.origin[0][1],
            snapshot.origin[0][2],
            snapshot.origin[1][0],
            snapshot.origin[1][1],
            snapshot.origin[1][2]);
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
