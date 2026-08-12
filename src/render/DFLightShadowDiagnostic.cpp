#include "PCH.h"

#include "render/DFLightShadowDiagnostic.h"
#include "render/ShadowResourceDiagnostic.h"
#include "render/StereoCamera.h"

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
        constexpr std::uintptr_t constructionEye0CallsiteRva = 0x029249AE;
        constexpr std::uintptr_t constructionEye1CallsiteRva = 0x029249E6;
        constexpr std::uintptr_t matrixMultiplyHelperRva = 0x00638660;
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
        constexpr std::uint32_t expectedShadowArraySize = 4;
        constexpr std::array<std::uint8_t, 5> originalPixelShadowPacketCall{
            0xE8, 0xC7, 0xD5, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 5> originalPixelDepthPacketCall{
            0xE8, 0x0F, 0xD4, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 5> originalConstructionEye0Call{
            0xE8, 0xAD, 0x3C, 0xD1, 0xFD
        };
        constexpr std::array<std::uint8_t, 5> originalConstructionEye1Call{
            0xE8, 0x75, 0x3C, 0xD1, 0xFD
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
        constexpr std::size_t shadowContextCameraOffset = 0xB8;
        constexpr std::size_t shadowContextCameraModeOffset = 0x180;
        constexpr std::size_t constructionCameraBasisOffset = 0x70;
        constexpr std::size_t constructionCameraBasisStride = 0x10;
        constexpr std::size_t constructionCameraPositionOffset = 0xA0;
        constexpr std::size_t constructionCameraScaleOffset = 0x178;
        constexpr std::size_t techniqueEyeTransformOffset = 0x310;
        constexpr std::size_t techniqueEyeTransformStride = 0x40;
        constexpr std::size_t constructionMatrixFloatCount = 16;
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

        // Fallout4VR.exe 1.2.72.0, raw slot-3 disassembly at 0x1429244B9
        // and 0x1429244E8. These instructions read two contiguous three-float
        // technique-state origins from +0x390 and +0x39C before constructing
        // the two final DFLight matrix blocks.
        constexpr std::uintptr_t firstTechniqueOriginIdentityRva = 0x029244B9;
        constexpr std::array<std::byte, 18> firstTechniqueOriginIdentity{
            std::byte{ 0xF3 }, std::byte{ 0x41 }, std::byte{ 0x0F },
            std::byte{ 0x10 }, std::byte{ 0x86 }, std::byte{ 0x90 },
            std::byte{ 0x03 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0xF3 }, std::byte{ 0x41 }, std::byte{ 0x0F },
            std::byte{ 0x10 }, std::byte{ 0x8E }, std::byte{ 0x94 },
            std::byte{ 0x03 }, std::byte{ 0x00 }, std::byte{ 0x00 }
        };
        constexpr std::uintptr_t remainingTechniqueOriginIdentityRva =
            0x029244E8;
        constexpr std::array<std::byte, 65> remainingTechniqueOriginIdentity{
            std::byte{ 0xF3 }, std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x86 }, std::byte{ 0x98 }, std::byte{ 0x03 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x4C }, std::byte{ 0x24 }, std::byte{ 0x24 }, std::byte{ 0xF3 },
            std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x8E }, std::byte{ 0xA0 }, std::byte{ 0x03 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x44 }, std::byte{ 0x24 }, std::byte{ 0x28 }, std::byte{ 0xF3 }, std::byte{ 0x41 },
            std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x86 }, std::byte{ 0x9C }, std::byte{ 0x03 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x44 },
            std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0x7C }, std::byte{ 0x24 }, std::byte{ 0x20 }, std::byte{ 0x44 }, std::byte{ 0x0F }, std::byte{ 0x29 },
            std::byte{ 0x7D }, std::byte{ 0x00 }, std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x11 }, std::byte{ 0x44 }, std::byte{ 0x24 }, std::byte{ 0x20 },
            std::byte{ 0xF3 }, std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x86 }, std::byte{ 0xA4 }, std::byte{ 0x03 }, std::byte{ 0x00 },
            std::byte{ 0x00 }
        };

        // Raw Fallout4VR 1.2.72.0 mode-3 DFLight construction reads the
        // camera owner/mode, camera position/basis/scale, and two technique
        // eye transforms before calling the exact matrix helper. These
        // disjoint identities keep every diagnostic dereference fail-closed.
        constexpr std::uintptr_t constructionOwnerIdentityRva = 0x02924489;
        constexpr std::array<std::byte, 81> constructionOwnerIdentity{
            std::byte{ 0x49 }, std::byte{ 0x8B }, std::byte{ 0x44 }, std::byte{ 0x24 }, std::byte{ 0x38 }, std::byte{ 0x4C }, std::byte{ 0x8B }, std::byte{ 0x20 },
            std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0x41 }, std::byte{ 0x68 }, std::byte{ 0x49 }, std::byte{ 0x8B }, std::byte{ 0x9C },
            std::byte{ 0x24 }, std::byte{ 0xB8 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x4C }, std::byte{ 0x89 }, std::byte{ 0x64 },
            std::byte{ 0x24 }, std::byte{ 0x58 }, std::byte{ 0x48 }, std::byte{ 0x89 }, std::byte{ 0x9D }, std::byte{ 0x80 }, std::byte{ 0x02 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0x3C }, std::byte{ 0xFF }, std::byte{ 0x74 }, std::byte{ 0x0B }, std::byte{ 0x0F }, std::byte{ 0xB6 }, std::byte{ 0xC8 },
            std::byte{ 0x49 }, std::byte{ 0x8B }, std::byte{ 0x42 }, std::byte{ 0x10 }, std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x3C }, std::byte{ 0x88 },
            std::byte{ 0xF3 }, std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x86 }, std::byte{ 0x90 }, std::byte{ 0x03 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0xF3 }, std::byte{ 0x41 }, std::byte{ 0x0F }, std::byte{ 0x10 }, std::byte{ 0x8E }, std::byte{ 0x94 }, std::byte{ 0x03 },
            std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0xAB }, std::byte{ 0xA0 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0x41 }, std::byte{ 0x8B }, std::byte{ 0x84 }, std::byte{ 0x24 }, std::byte{ 0x80 }, std::byte{ 0x01 }, std::byte{ 0x00 },
            std::byte{ 0x00 }
        };
        constexpr std::uintptr_t constructionScaleIdentityRva = 0x0292452F;
        constexpr std::array<std::byte, 8> constructionScaleIdentity{
            std::byte{ 0xF3 }, std::byte{ 0x0F }, std::byte{ 0x10 },
            std::byte{ 0x8B }, std::byte{ 0x78 }, std::byte{ 0x01 },
            std::byte{ 0x00 }, std::byte{ 0x00 }
        };
        constexpr std::uintptr_t constructionMode3SourceIdentityRva =
            0x029245DF;
        constexpr std::array<std::byte, 36> constructionMode3SourceIdentity{
            std::byte{ 0x83 }, std::byte{ 0xF8 }, std::byte{ 0x03 }, std::byte{ 0x0F }, std::byte{ 0x85 }, std::byte{ 0xBD }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x00 }, std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0x83 }, std::byte{ 0xA0 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x00 },
            std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0xBB }, std::byte{ 0x90 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x44 },
            std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0x4B }, std::byte{ 0x70 }, std::byte{ 0x44 }, std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0x83 },
            std::byte{ 0x80 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x00 }
        };
        constexpr std::uintptr_t constructionMultiplyIdentityRva =
            0x0292499B;
        constexpr std::array<std::byte, 80> constructionMultiplyIdentity{
            std::byte{ 0x4D }, std::byte{ 0x8D }, std::byte{ 0x86 }, std::byte{ 0x10 }, std::byte{ 0x03 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x48 },
            std::byte{ 0x8D }, std::byte{ 0x54 }, std::byte{ 0x24 }, std::byte{ 0x70 }, std::byte{ 0x48 }, std::byte{ 0x8D }, std::byte{ 0x8D }, std::byte{ 0x50 },
            std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0xE8 }, std::byte{ 0xAD }, std::byte{ 0x3C }, std::byte{ 0xD1 }, std::byte{ 0xFD },
            std::byte{ 0x4D }, std::byte{ 0x8D }, std::byte{ 0x86 }, std::byte{ 0x50 }, std::byte{ 0x03 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x48 },
            std::byte{ 0x8D }, std::byte{ 0x95 }, std::byte{ 0x90 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x48 }, std::byte{ 0x8D },
            std::byte{ 0x8D }, std::byte{ 0x50 }, std::byte{ 0x01 }, std::byte{ 0x00 }, std::byte{ 0x00 }, std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0x00 },
            std::byte{ 0x0F }, std::byte{ 0x29 }, std::byte{ 0x07 }, std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0x48 }, std::byte{ 0x10 }, std::byte{ 0x0F },
            std::byte{ 0x29 }, std::byte{ 0x4F }, std::byte{ 0x10 }, std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0x40 }, std::byte{ 0x20 }, std::byte{ 0x0F },
            std::byte{ 0x29 }, std::byte{ 0x47 }, std::byte{ 0x20 }, std::byte{ 0x0F }, std::byte{ 0x28 }, std::byte{ 0x48 }, std::byte{ 0x30 }, std::byte{ 0x0F },
            std::byte{ 0x29 }, std::byte{ 0x4F }, std::byte{ 0x30 }, std::byte{ 0xE8 }, std::byte{ 0x75 }, std::byte{ 0x3C }, std::byte{ 0xD1 }, std::byte{ 0xFD }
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
        using MatrixMultiplyFunction = void*(__fastcall*)(
            void* output,
            const void* left,
            const void* right);

        struct ConstructionCallPayload
        {
            std::array<float, constructionMatrixFloatCount> left{};
            std::array<float, constructionMatrixFloatCount> right{};
            std::array<float, constructionMatrixFloatCount> output{};
        };

        struct PendingConstructionCall
        {
            bool valid{};
            ConstructionCallPayload eye0{};
        };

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
            DFLightConstructionSnapshot construction{};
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

        std::mutex lifecycleMutex;
        TechniqueSetupFunction originalTechniqueSetup{};
        PacketResourceStageFunction originalPixelResourcePacketStage{};
        MatrixMultiplyFunction originalMatrixMultiply{};
        void** techniqueSetupCell{};
        std::uintptr_t pixelShadowPacketCallsite{};
        std::uintptr_t pixelDepthPacketCallsite{};
        runtime::ExecutableCallPatch pixelShadowPacketPatch;
        runtime::ExecutableCallPatch pixelDepthPacketPatch;
        runtime::ExecutableCallPatch constructionEye0CallPatch;
        runtime::ExecutableCallPatch constructionEye1CallPatch;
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
        std::atomic_bool capturedConstructionValid{};
        std::atomic_uintptr_t capturedConstructionCamera{};
        std::atomic_uint32_t capturedConstructionCameraMode{};
        std::atomic_uint32_t capturedConstructionCameraScaleBits{};
        std::array<std::atomic_uint32_t, 12>
            capturedConstructionCameraBasisBits{};
        std::array<std::atomic_uint32_t, 4>
            capturedConstructionCameraPositionBits{};
        std::array<std::atomic_uint32_t, dFLightEyeCount * 16>
            capturedConstructionEyeTransformBits{};
        std::atomic_uint64_t constructionCallCaptureAttempts{};
        std::atomic_uint64_t rejectedConstructionCallCaptures{};
        std::atomic_flag constructionCallWriter = ATOMIC_FLAG_INIT;
        std::atomic_bool capturedConstructionCallComplete{};
        std::array<std::atomic_uint32_t,
            dFLightEyeCount * constructionMatrixFloatCount>
            capturedConstructionCallLeftBits{};
        std::array<std::atomic_uint32_t,
            dFLightEyeCount * constructionMatrixFloatCount>
            capturedConstructionCallRightBits{};
        std::array<std::atomic_uint32_t,
            dFLightEyeCount * constructionMatrixFloatCount>
            capturedConstructionCallOutputBits{};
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
        thread_local PendingConstructionCall pendingConstructionCall;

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
        void* __fastcall hookConstructionEye0Matrix(
            void* output,
            const void* left,
            const void* right) noexcept;
        void* __fastcall hookConstructionEye1Matrix(
            void* output,
            const void* left,
            const void* right) noexcept;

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

        [[nodiscard]] bool captureConstructionInputs(
            const void* pass,
            const void* techniqueState,
            DFLightConstructionSnapshot& output) noexcept
        {
            output = {};
            std::uintptr_t shadowContextHandle{};
            std::uintptr_t shadowContext{};
            if (!readValue(
                    pass,
                    passShadowContextHandleOffset,
                    shadowContextHandle) ||
                !readValue(
                    reinterpret_cast<const void*>(shadowContextHandle),
                    0,
                    shadowContext) ||
                !readValue(
                    reinterpret_cast<const void*>(shadowContext),
                    shadowContextCameraOffset,
                    output.camera) ||
                !readValue(
                    reinterpret_cast<const void*>(shadowContext),
                    shadowContextCameraModeOffset,
                    output.cameraMode) ||
                !readValue(
                    reinterpret_cast<const void*>(output.camera),
                    constructionCameraPositionOffset,
                    output.cameraPosition) ||
                !readValue(
                    reinterpret_cast<const void*>(output.camera),
                    constructionCameraScaleOffset,
                    output.cameraScale)) {
                return false;
            }
            for (std::size_t basis = 0;
                 basis < output.cameraBasis.size();
                 ++basis) {
                if (!readValue(
                        reinterpret_cast<const void*>(output.camera),
                        constructionCameraBasisOffset +
                            basis * constructionCameraBasisStride,
                        output.cameraBasis[basis])) {
                    return false;
                }
            }
            for (std::size_t eye = 0;
                 eye < output.eyeTransform.size();
                 ++eye) {
                if (!readValue(
                        techniqueState,
                        techniqueEyeTransformOffset +
                            eye * techniqueEyeTransformStride,
                        output.eyeTransform[eye])) {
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
            // The raw dispatch has dedicated modes 2/3/5/6 and a shared
            // fallback used by the live mode 1. cameraScale (+0x178) is not
            // consumed by every branch, so this snapshot describes readable
            // source state; the exact helper-call capture below is the
            // authority for the operands actually selected by the branch.
            output.valid = std::isfinite(output.cameraScale) &&
                finiteValues(output.cameraPosition) &&
                std::all_of(
                    output.cameraBasis.begin(),
                    output.cameraBasis.end(),
                    finiteValues) &&
                std::all_of(
                    output.eyeTransform.begin(),
                    output.eyeTransform.end(),
                    finiteValues);
            return output.valid;
        }

        void publishConstructionInputs(
            const DFLightConstructionSnapshot& input) noexcept
        {
            capturedConstructionValid.store(
                input.valid,
                std::memory_order_relaxed);
            capturedConstructionCamera.store(
                input.camera,
                std::memory_order_relaxed);
            capturedConstructionCameraMode.store(
                input.cameraMode,
                std::memory_order_relaxed);
            capturedConstructionCameraScaleBits.store(
                std::bit_cast<std::uint32_t>(input.cameraScale),
                std::memory_order_relaxed);
            for (std::size_t basis = 0;
                 basis < input.cameraBasis.size();
                 ++basis) {
                for (std::size_t component = 0;
                     component < input.cameraBasis[basis].size();
                     ++component) {
                    const auto index = basis * 4 + component;
                    capturedConstructionCameraBasisBits[index].store(
                        std::bit_cast<std::uint32_t>(
                            input.cameraBasis[basis][component]),
                        std::memory_order_relaxed);
                }
            }
            for (std::size_t component = 0;
                 component < input.cameraPosition.size();
                 ++component) {
                capturedConstructionCameraPositionBits[component].store(
                    std::bit_cast<std::uint32_t>(
                        input.cameraPosition[component]),
                    std::memory_order_relaxed);
            }
            for (std::size_t eye = 0;
                 eye < input.eyeTransform.size();
                 ++eye) {
                for (std::size_t component = 0;
                     component < input.eyeTransform[eye].size();
                     ++component) {
                    const auto index = eye * 16 + component;
                    capturedConstructionEyeTransformBits[index].store(
                        std::bit_cast<std::uint32_t>(
                            input.eyeTransform[eye][component]),
                        std::memory_order_relaxed);
                }
            }
        }

        void readPublishedConstructionInputs(
            DFLightConstructionSnapshot& output) noexcept
        {
            output.valid = capturedConstructionValid.load(
                std::memory_order_relaxed);
            output.camera = capturedConstructionCamera.load(
                std::memory_order_relaxed);
            output.cameraMode = capturedConstructionCameraMode.load(
                std::memory_order_relaxed);
            output.cameraScale = std::bit_cast<float>(
                capturedConstructionCameraScaleBits.load(
                    std::memory_order_relaxed));
            for (std::size_t basis = 0;
                 basis < output.cameraBasis.size();
                 ++basis) {
                for (std::size_t component = 0;
                     component < output.cameraBasis[basis].size();
                     ++component) {
                    const auto index = basis * 4 + component;
                    output.cameraBasis[basis][component] =
                        std::bit_cast<float>(
                            capturedConstructionCameraBasisBits[index].load(
                                std::memory_order_relaxed));
                }
            }
            for (std::size_t component = 0;
                 component < output.cameraPosition.size();
                 ++component) {
                output.cameraPosition[component] = std::bit_cast<float>(
                    capturedConstructionCameraPositionBits[component].load(
                        std::memory_order_relaxed));
            }
            for (std::size_t eye = 0;
                 eye < output.eyeTransform.size();
                 ++eye) {
                for (std::size_t component = 0;
                     component < output.eyeTransform[eye].size();
                     ++component) {
                    const auto index = eye * 16 + component;
                    output.eyeTransform[eye][component] =
                        std::bit_cast<float>(
                            capturedConstructionEyeTransformBits[index].load(
                                std::memory_order_relaxed));
                }
            }
            output.call.attempts = constructionCallCaptureAttempts.load(
                std::memory_order_relaxed);
            output.call.rejected = rejectedConstructionCallCaptures.load(
                std::memory_order_relaxed);
            output.call.complete = capturedConstructionCallComplete.load(
                std::memory_order_acquire);
            if (!output.call.complete) {
                return;
            }
            for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                for (std::size_t component = 0;
                     component < constructionMatrixFloatCount;
                     ++component) {
                    const auto index =
                        eye * constructionMatrixFloatCount + component;
                    output.call.leftInput[eye][component] =
                        std::bit_cast<float>(
                            capturedConstructionCallLeftBits[index].load(
                                std::memory_order_relaxed));
                    output.call.rightInput[eye][component] =
                        std::bit_cast<float>(
                            capturedConstructionCallRightBits[index].load(
                                std::memory_order_relaxed));
                    output.call.output[eye][component] =
                        std::bit_cast<float>(
                            capturedConstructionCallOutputBits[index].load(
                                std::memory_order_relaxed));
                }
            }
        }

        [[nodiscard]] bool captureConstructionMatrix(
            const void* source,
            std::array<float, constructionMatrixFloatCount>& output) noexcept
        {
            if (!isReadableRange(source, sizeof(output))) {
                return false;
            }
            std::memcpy(output.data(), source, sizeof(output));
            return std::all_of(
                output.begin(),
                output.end(),
                [](float value) {
                    return std::isfinite(value);
                });
        }

        void publishConstructionCallPair(
            const ConstructionCallPayload& eye0,
            const ConstructionCallPayload& eye1) noexcept
        {
            const std::array<const ConstructionCallPayload*, dFLightEyeCount>
                payloads{ &eye0, &eye1 };
            for (std::size_t eye = 0; eye < payloads.size(); ++eye) {
                const auto& payload = *payloads[eye];
                for (std::size_t component = 0;
                     component < constructionMatrixFloatCount;
                     ++component) {
                    const auto index =
                        eye * constructionMatrixFloatCount + component;
                    capturedConstructionCallLeftBits[index].store(
                        std::bit_cast<std::uint32_t>(payload.left[component]),
                        std::memory_order_relaxed);
                    capturedConstructionCallRightBits[index].store(
                        std::bit_cast<std::uint32_t>(payload.right[component]),
                        std::memory_order_relaxed);
                    capturedConstructionCallOutputBits[index].store(
                        std::bit_cast<std::uint32_t>(payload.output[component]),
                        std::memory_order_relaxed);
                }
            }
            capturedConstructionCallComplete.store(
                true,
                std::memory_order_release);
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

        [[nodiscard]] bool ownsConstructionEye0Call() noexcept
        {
            return constructionEye0CallPatch.ownsCode();
        }

        [[nodiscard]] bool ownsConstructionEye1Call() noexcept
        {
            return constructionEye1CallPatch.ownsCode();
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
                payload.textureArraySize == expectedShadowArraySize &&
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
                payload.viewArraySize ==
                    expectedShadowArraySize;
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
            void* pass,
            void* compiledProgram,
            void* techniqueState,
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
            (void)captureConstructionInputs(
                pass,
                techniqueState,
                payload.construction);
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
            publishConstructionInputs(payload.construction);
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
            void* pass,
            void* compiledProgram,
            void* techniqueState) noexcept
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
            if (!buildCapture(
                    pass,
                    compiledProgram,
                    techniqueState,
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

        void* __fastcall hookConstructionEye0Matrix(
            void* output,
            const void* left,
            const void* right) noexcept
        {
            pendingConstructionCall.valid = false;
            const auto capture =
                !capturedConstructionCallComplete.load(
                    std::memory_order_acquire);
            bool inputsValid{};
            if (capture) {
                constructionCallCaptureAttempts.fetch_add(
                    1,
                    std::memory_order_relaxed);
                inputsValid = captureConstructionMatrix(
                                  left,
                                  pendingConstructionCall.eye0.left) &&
                    captureConstructionMatrix(
                                  right,
                                  pendingConstructionCall.eye0.right);
            }

            auto* result = originalMatrixMultiply(output, left, right);
            if (capture) {
                pendingConstructionCall.valid = inputsValid &&
                    captureConstructionMatrix(
                        output,
                        pendingConstructionCall.eye0.output);
                if (!pendingConstructionCall.valid) {
                    rejectedConstructionCallCaptures.fetch_add(
                        1,
                        std::memory_order_relaxed);
                }
            }
            return result;
        }

        void* __fastcall hookConstructionEye1Matrix(
            void* output,
            const void* left,
            const void* right) noexcept
        {
            ConstructionCallPayload eye1;
            const auto capture = pendingConstructionCall.valid &&
                !capturedConstructionCallComplete.load(
                    std::memory_order_acquire);
            const auto inputsValid = capture &&
                captureConstructionMatrix(left, eye1.left) &&
                captureConstructionMatrix(right, eye1.right);

            auto* result = originalMatrixMultiply(output, left, right);
            const auto pairValid = inputsValid &&
                captureConstructionMatrix(output, eye1.output);
            if (capture && !pairValid) {
                rejectedConstructionCallCaptures.fetch_add(
                    1,
                    std::memory_order_relaxed);
            } else if (pairValid &&
                       !constructionCallWriter.test_and_set(
                           std::memory_order_acquire)) {
                if (!capturedConstructionCallComplete.load(
                        std::memory_order_relaxed)) {
                    publishConstructionCallPair(
                        pendingConstructionCall.eye0,
                        eye1);
                }
                constructionCallWriter.clear(std::memory_order_release);
            }
            pendingConstructionCall.valid = false;
            return result;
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
            captureDirectionalConstants(
                pass,
                compiledProgram,
                techniqueState);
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
                readPublishedConstructionInputs(output.construction);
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

        [[nodiscard]] bool readGpuBindingSnapshot(
            DFLightGpuBindingSnapshot& output) noexcept
        {
            output = {};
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

    bool installDFLightShadowDiagnostic() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        if (installed.load(std::memory_order_acquire)) {
            return ownsTechniqueHook() && ownsPixelShadowPacketCall() &&
                ownsPixelDepthPacketCall() && ownsConstructionEye0Call() &&
                ownsConstructionEye1Call() &&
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
            firstTechniqueOriginIdentityRva +
                    firstTechniqueOriginIdentity.size() >
                executableImageSize ||
            remainingTechniqueOriginIdentityRva +
                    remainingTechniqueOriginIdentity.size() >
                executableImageSize ||
            constructionOwnerIdentityRva +
                    constructionOwnerIdentity.size() >
                executableImageSize ||
            constructionScaleIdentityRva +
                    constructionScaleIdentity.size() >
                executableImageSize ||
            constructionMode3SourceIdentityRva +
                    constructionMode3SourceIdentity.size() >
                executableImageSize ||
            constructionMultiplyIdentityRva +
                    constructionMultiplyIdentity.size() >
                executableImageSize ||
            constructionEye0CallsiteRva +
                    originalConstructionEye0Call.size() >
                executableImageSize ||
            constructionEye1CallsiteRva +
                    originalConstructionEye1Call.size() >
                executableImageSize ||
            matrixMultiplyHelperRva >= executableImageSize ||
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
        const auto constructionEye0Callsite =
            moduleBase + constructionEye0CallsiteRva;
        const auto constructionEye1Callsite =
            moduleBase + constructionEye1CallsiteRva;
        const auto expectedMatrixMultiply =
            moduleBase + matrixMultiplyHelperRva;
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
                firstTechniqueOriginIdentityRva,
                firstTechniqueOriginIdentity) ||
            !exactExecutableIdentity(
                remainingTechniqueOriginIdentityRva,
                remainingTechniqueOriginIdentity) ||
            !exactExecutableIdentity(
                constructionOwnerIdentityRva,
                constructionOwnerIdentity) ||
            !exactExecutableIdentity(
                constructionScaleIdentityRva,
                constructionScaleIdentity) ||
            !exactExecutableIdentity(
                constructionMode3SourceIdentityRva,
                constructionMode3SourceIdentity) ||
            !exactExecutableIdentity(
                constructionMultiplyIdentityRva,
                constructionMultiplyIdentity) ||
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
            !runtime::matchesProcessBytes(
                constructionEye0Callsite,
                originalConstructionEye0Call) ||
            !runtime::callTargets(
                constructionEye0Callsite,
                expectedMatrixMultiply) ||
            !runtime::matchesProcessBytes(
                constructionEye1Callsite,
                originalConstructionEye1Call) ||
            !runtime::callTargets(
                constructionEye1Callsite,
                expectedMatrixMultiply) ||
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
        originalMatrixMultiply = reinterpret_cast<MatrixMultiplyFunction>(
            expectedMatrixMultiply);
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
        constructionEye0CallPatch.configure(
            constructionEye0Callsite,
            originalConstructionEye0Call);
        constructionEye1CallPatch.configure(
            constructionEye1Callsite,
            originalConstructionEye1Call);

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
            originalMatrixMultiply = nullptr;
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
            const auto constructionEye1Restored =
                constructionEye1CallPatch.rollback();
            const auto constructionEye0Restored =
                constructionEye0CallPatch.rollback();
            const auto depthCallRestored = pixelDepthPacketPatch.rollback();
            const auto packetCallRestored = pixelShadowPacketPatch.rollback();
            const auto techniqueRollback = patchPointerCell(
                techniqueCell,
                reinterpret_cast<void*>(&hookTechniqueSetup),
                expectedTechnique);
            const auto techniqueStillOwned = ownsTechniqueHook();
            const auto packetCallStillOwned = ownsPixelShadowPacketCall();
            const auto depthCallStillOwned = ownsPixelDepthPacketCall();
            const auto constructionEye0StillOwned =
                ownsConstructionEye0Call();
            const auto constructionEye1StillOwned =
                ownsConstructionEye1Call();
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
            if (!constructionEye0StillOwned &&
                !constructionEye1StillOwned) {
                originalMatrixMultiply = nullptr;
            }
            protectionRestored.store(false, std::memory_order_release);
            installed.store(false, std::memory_order_release);
            logging::critical(
                "DFLight packet/construction call patch failed; rollback=[constructionRestored={}/{},constructionStillOwned={}/{},depthCallRestored={},shadowCallRestored={},depthCallStillOwned={},shadowCallStillOwned={},techniqueStillOwned={},techniqueProtectionRestored={},techniqueRolledBack={}].",
                constructionEye0Restored,
                constructionEye1Restored,
                constructionEye0StillOwned,
                constructionEye1StillOwned,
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
            constructionEye0CallPatch.markPotentiallyInstalled();
            const auto constructionEye0Original =
                F4SE::GetTrampoline().write_call<5>(
                    constructionEye0Callsite,
                    hookConstructionEye0Matrix);
            const auto constructionEye0Captured =
                constructionEye0CallPatch.captureInstalledBytes();
            if (constructionEye0Original != expectedMatrixMultiply ||
                !constructionEye0Captured) {
                rollbackTransaction();
                return false;
            }
            constructionEye1CallPatch.markPotentiallyInstalled();
            const auto constructionEye1Original =
                F4SE::GetTrampoline().write_call<5>(
                    constructionEye1Callsite,
                    hookConstructionEye1Matrix);
            const auto constructionEye1Captured =
                constructionEye1CallPatch.captureInstalledBytes();
            if (constructionEye1Original != expectedMatrixMultiply ||
                !constructionEye1Captured) {
                rollbackTransaction();
                return false;
            }
        } catch (const std::exception& error) {
            rollbackTransaction();
            logging::critical(
                "DFLight packet/construction call patch threw an exception: {}",
                error.what());
            return false;
        } catch (...) {
            rollbackTransaction();
            logging::critical(
                "DFLight packet/construction call patch threw an unknown exception.");
            return false;
        }

        protectionRestored.store(true, std::memory_order_release);
        installed.store(true, std::memory_order_release);
        logging::info(
            "Installed verified Fallout4VR DFLight shadow diagnostics (slot-2 cell=0x{:X}, slot-3 cell=0x{:X}, packet PS callsites=[t3=0x{:X},t5=0x{:X}], packet stage=0x{:X}, construction calls=[eye0=0x{:X},eye1=0x{:X}], matrixHelper=0x{:X}).",
            reinterpret_cast<std::uintptr_t>(packetCell),
            reinterpret_cast<std::uintptr_t>(techniqueCell),
            pixelDepthPacketCallsite,
            pixelShadowPacketCallsite,
            expectedPacketResourceStage,
            constructionEye0Callsite,
            constructionEye1Callsite,
            expectedMatrixMultiply);
        return true;
    }

    bool ownsDFLightShadowDiagnosticHook() noexcept
    {
        // This is intentionally an any-owned test. A partial installation
        // failure must keep the DLL resident while the published vtable entry
        // or any executable callsite still targets plugin code.
        return ownsTechniqueHook() || ownsPixelShadowPacketCall() ||
            ownsPixelDepthPacketCall() || ownsConstructionEye0Call() ||
            ownsConstructionEye1Call();
    }

    DFLightShadowDiagnosticSnapshot
        dFLightShadowDiagnosticSnapshot() noexcept
    {
        DFLightShadowDiagnosticSnapshot result;
        result.installed = installed.load(std::memory_order_acquire);
        result.techniqueVtableOwned = ownsTechniqueHook();
        result.bindingCallOwned = ownsPixelShadowPacketCall();
        result.depthBindingCallOwned = ownsPixelDepthPacketCall();
        result.constructionEye0CallOwned = ownsConstructionEye0Call();
        result.constructionEye1CallOwned = ownsConstructionEye1Call();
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

        struct DFLightContextBindingState
        {
            Microsoft::WRL::ComPtr<ID3D11DeviceContext> context;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> depthView;
            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shadowView;
            Microsoft::WRL::ComPtr<ID3D11SamplerState> comparisonSampler;
            // The verified registry below owns this object for process
            // lifetime. This is only the current pipeline identity.
            ID3D11PixelShader* pixelShader{};
        };

        std::array<DFLightContextBindingState, maximumDFLightBindingContexts>
            dFLightContextBindings{};
        std::atomic_flag dFLightContextBindingWriter = ATOMIC_FLAG_INIT;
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

        void publishDFLightGpuBinding(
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
                return;
            }
            std::size_t depthIndex{ invalidQualifiedDepthResourceIndex };
            std::size_t shadowIndex{ invalidQualifiedShadowResourceIndex };
            if (!selectQualifiedDepthResource(depthView, depthIndex) ||
                !selectQualifiedShadowResource(shadowView, shadowIndex)) {
                return;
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
                return;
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
                return;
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
                return;
            }

            if (gpuBindingWriter.test_and_set(std::memory_order_acquire)) {
                gpuBindingContendedPublications.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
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
                return;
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
            publishDFLightGpuBinding(
                context,
                state->pixelShader,
                state->depthView.Get(),
                state->shadowView.Get(),
                state->comparisonSampler.Get());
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
            publishDFLightGpuBinding(
                context,
                state->pixelShader,
                state->depthView.Get(),
                state->shadowView.Get(),
                state->comparisonSampler.Get());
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
        }
        dFLightContextBindingWriter.clear(std::memory_order_release);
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
        const auto dFLightConstantBufferCount =
            qualifiedNativeDFLightConstantBufferCount.load(
                std::memory_order_acquire);
        const auto stereoConstantBufferCount =
            qualifiedNativeStereoConstantBufferCount.load(
                std::memory_order_acquire);
        const auto cameraConstantBufferCount =
            qualifiedNativeCameraConstantBufferCount.load(
                std::memory_order_acquire);
        if (snapshot.qualifiedNativeDFLightConstantBufferIndex >=
                dFLightConstantBufferCount ||
            snapshot.qualifiedNativeDFLightConstantBufferIndex >=
                maximumQualifiedNativeConstantBuffers ||
            snapshot.qualifiedNativeStereoConstantBufferIndex >=
                stereoConstantBufferCount ||
            snapshot.qualifiedNativeStereoConstantBufferIndex >=
                maximumQualifiedNativeConstantBuffers ||
            snapshot.qualifiedNativeCameraConstantBufferIndex >=
                cameraConstantBufferCount ||
            snapshot.qualifiedNativeCameraConstantBufferIndex >=
                maximumQualifiedNativeConstantBuffers) {
            output.Reset();
            comparisonSampler.Reset();
            return false;
        }
        nativeDFLightConstantBuffer =
            qualifiedNativeDFLightConstantBufferOwners[
                snapshot.qualifiedNativeDFLightConstantBufferIndex];
        nativeStereoConstantBuffer =
            qualifiedNativeStereoConstantBufferOwners[
                snapshot.qualifiedNativeStereoConstantBufferIndex];
        nativeCameraConstantBuffer =
            qualifiedNativeCameraConstantBufferOwners[
                snapshot.qualifiedNativeCameraConstantBufferIndex];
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
            readPublishedConstructionInputs(output.construction);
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
            "DFLight shadow snapshot [{}]: installed={}, owned=[all={},techniqueVtable={},t3Call={},t5Call={},construction={}/{}], identity=[technique={},t3Call={},t5Call={},protectionRestored={}], stable={}, invocations={}, directional={}, captures={}, rejected={}, resourcePairingFailures={}, contended={}, activeResourceEntry=0x{:X}, reportQueued={}, reportCompleted={}, reportQueueFailures={}, descriptor=0x{:08X}, metadata=0x{:X}, constantGroup=0x{:X}, staging=0x{:X}, locations=[splitBlend={},splitDistances={},matrices={},projection={},filter={}], valid=[{},{},{},{}], splitBlend=[{},{},{},{}], splitDistances=[{},{},{},{}], projection=[{},{},{},{}]/[{},{},{},{}], filter=[{},{},{},{}].",
            trigger ? trigger : "unknown",
            snapshot.installed,
            snapshot.techniqueVtableOwned &&
                snapshot.depthBindingCallOwned &&
                snapshot.bindingCallOwned &&
                snapshot.constructionEye0CallOwned &&
                snapshot.constructionEye1CallOwned,
            snapshot.techniqueVtableOwned,
            snapshot.depthBindingCallOwned,
            snapshot.bindingCallOwned,
            snapshot.constructionEye0CallOwned,
            snapshot.constructionEye1CallOwned,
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
        const auto& construction = snapshot.construction;
        logging::info(
            "DFLight construction source [{}]: valid={}, camera=0x{:X}, mode={}, scale={}, position=[{},{},{},{}], basis=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]].",
            trigger ? trigger : "unknown",
            construction.valid,
            construction.camera,
            construction.cameraMode,
            construction.cameraScale,
            construction.cameraPosition[0],
            construction.cameraPosition[1],
            construction.cameraPosition[2],
            construction.cameraPosition[3],
            construction.cameraBasis[0][0],
            construction.cameraBasis[0][1],
            construction.cameraBasis[0][2],
            construction.cameraBasis[0][3],
            construction.cameraBasis[1][0],
            construction.cameraBasis[1][1],
            construction.cameraBasis[1][2],
            construction.cameraBasis[1][3],
            construction.cameraBasis[2][0],
            construction.cameraBasis[2][1],
            construction.cameraBasis[2][2],
            construction.cameraBasis[2][3]);
        for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
            const auto& transform = construction.eyeTransform[eye];
            logging::info(
                "DFLight construction eye transform [{}]: eye={}, rows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]].",
                trigger ? trigger : "unknown",
                eye,
                transform[0],
                transform[1],
                transform[2],
                transform[3],
                transform[4],
                transform[5],
                transform[6],
                transform[7],
                transform[8],
                transform[9],
                transform[10],
                transform[11],
                transform[12],
                transform[13],
                transform[14],
                transform[15]);
        }
        logging::info(
            "DFLight construction helper capture [{}]: complete={}, attempts={}, rejected={}.",
            trigger ? trigger : "unknown",
            construction.call.complete,
            construction.call.attempts,
            construction.call.rejected);
        if (construction.call.complete) {
            const auto logMatrix = [trigger](
                                       const char* role,
                                       std::size_t eye,
                                       const auto& matrix) {
                logging::info(
                    "DFLight construction helper matrix [{}]: eye={}, role={}, rows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]].",
                    trigger ? trigger : "unknown",
                    eye,
                    role,
                    matrix[0],
                    matrix[1],
                    matrix[2],
                    matrix[3],
                    matrix[4],
                    matrix[5],
                    matrix[6],
                    matrix[7],
                    matrix[8],
                    matrix[9],
                    matrix[10],
                    matrix[11],
                    matrix[12],
                    matrix[13],
                    matrix[14],
                    matrix[15]);
            };
            for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                logMatrix("left", eye, construction.call.leftInput[eye]);
                logMatrix("right", eye, construction.call.rightInput[eye]);
                logMatrix("output", eye, construction.call.output[eye]);
            }
        }
        logging::info(
            "DFLight GPU binding [{}]: stable={}, bindingId={}, observations={}, qualifiedPairs={}, contended={}, verifiedShader=[created={}/{},bound={}/{},object=0x{:X},index={},bytecodeSize={},checksumWords={:08X}/{:08X}/{:08X}/{:08X},verified={}], firstReport=[queued={},completed={},queueFailures={}], context=0x{:X}, views=[t3=0x{:X},t5=0x{:X}], comparisonSampler=0x{:X}, nativeConstantBuffers=[b2=0x{:X}/{} bytes,b8=0x{:X}/{} bytes,b12=0x{:X}/{} bytes], qualified=[t3={},t5={},sampler={},b2={},b8={},b12={}], samplerDesc=[filter={},address={}/{}/{},comparison={}].",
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
