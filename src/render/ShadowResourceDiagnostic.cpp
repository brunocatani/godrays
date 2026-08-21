#include "PCH.h"

#include "render/ShadowResourceDiagnostic.h"

#include "render/SunbeamsDrawDiagnostic.h"
#include "render/SunbeamsStereoFix.h"
#include "render/SunbeamsWorldVolume.h"

#include "render/D3D11Bootstrap.h"
#include "render/DepthResourceDiagnostic.h"
#include "render/DFCompositeSceneProbe.h"
#include "render/DFLightShadowDiagnostic.h"
#include "render/GfsdkDescriptors.h"
#include "render/GfsdkResourceProbe.h"
#include "runtime/ExecutableCallPatch.h"
#include "support/Logger.h"

#include <MinHook.h>

#include <array>
#include <bit>
#include <cmath>
#include <cstring>
#include <limits>

#include <d3d11.h>
#include <wrl/client.h>

namespace godrays::render
{
    namespace
    {
        constexpr std::uintptr_t directionalShadowRenderRva = 0x290D640;
        constexpr std::array<std::uintptr_t, directionalShadowCallsiteCount>
            renderCallsiteRvas{
                0x2844099,
                0x2844154,
                0x2847921
            };
        constexpr std::size_t callsitePrefixSize = 16;
        constexpr std::uint64_t maximumCaptureAttempts = 16384;
        constexpr std::size_t maximumRetainedDepthViews = 64;
        constexpr std::size_t outputMergerSetRenderTargetsVtableIndex = 33;
        constexpr std::size_t pixelShaderSetResourcesVtableIndex = 8;
        constexpr std::size_t pixelShaderSetSamplersVtableIndex = 10;
        constexpr std::size_t createPixelShaderVtableIndex = 15;
        constexpr std::size_t pixelShaderSetShaderVtableIndex = 9;
        constexpr std::size_t drawIndexedVtableIndex = 12;
        constexpr std::size_t drawVtableIndex = 13;
        constexpr std::size_t drawIndexedInstancedVtableIndex = 20;
        constexpr std::size_t drawInstancedVtableIndex = 21;
        constexpr std::uintptr_t threadedRendererPredicateRva = 0x1D4B6C0;
        constexpr std::uintptr_t immediateExecutionPredicateRva = 0x27E0D50;
        constexpr std::uintptr_t secondaryCommandModeRva = 0x27E0DC0;

        // Raw Fallout4VR 1.2.72 producer 0x14290DBD0 writes the
        // owner-level split/bounds arrays and each entry camera immediately
        // before the retained directional-shadow renderer consumes them.
        constexpr std::uintptr_t cascadeProducerRva = 0x290DBD0;
        constexpr std::uintptr_t cascadeSplitWriteRva = 0x290E781;
        constexpr std::uintptr_t cascadeBoundsWriteRva = 0x290EA2B;
        constexpr std::uintptr_t cascadeCameraTransformWriteRva = 0x290EBAC;
        constexpr std::uintptr_t cascadeQuantizationWriteRva = 0x290EFB1;
        constexpr std::uintptr_t cascadeCameraCropWriteRva = 0x290F591;
        constexpr std::uintptr_t cascadeProjectionBuilderCallRva =
            0x2932134;
        constexpr std::uintptr_t cascadeProjectionBuilderInstructionRva =
            0x2932153;
        constexpr std::uintptr_t cascadeProjectionBuilderRva = 0x286F350;
        constexpr std::uintptr_t cascadeProjectionBasisReadRva = 0x286F420;
        constexpr std::uintptr_t cascadeProjectionPositionReadRva =
            0x286F5E7;
        constexpr std::uintptr_t cascadeProjectionStoreRva = 0x286F74E;

        constexpr std::uintptr_t cascadeCountOffset = 0x190;
        constexpr std::uintptr_t cascadeEntriesOffset = 0x198;
        constexpr std::uintptr_t cascadeSplitDistanceOffset = 0x240;
        constexpr std::uintptr_t cascadeLightSpaceBoundsOffset = 0x250;
        constexpr std::uintptr_t cascadeLightSpaceBoundsStride = 0x18;
        constexpr std::uintptr_t cascadeEntryStride = 0x110;
        constexpr std::uintptr_t cascadeNativeProjectionOffset = 0x00;
        constexpr std::uintptr_t cascadeCameraOffset = 0x40;
        constexpr std::uintptr_t cascadePrimaryExecutorOffset = 0x50;
        constexpr std::uintptr_t cascadeSecondaryExecutorOffset = 0x58;
        constexpr std::uintptr_t cascadeTransformedVector0Offset = 0x70;
        constexpr std::uintptr_t cascadeTransformedVector1Offset = 0x80;
        constexpr std::uintptr_t cascadeTexelScaleOffset = 0xE0;
        constexpr std::uintptr_t cascadeQuantizationDivisorOffset = 0xE4;
        constexpr std::uintptr_t cascadeQuantizedBoundsOffset = 0xE8;
        constexpr std::uintptr_t cascadeCameraTransformOffset = 0x30;
        constexpr std::uintptr_t cascadeCameraPositionOffset = 0x60;
        constexpr std::uintptr_t cascadeProjectionBasisOffset = 0x70;
        constexpr std::uintptr_t cascadeProjectionBasisStride = 0x10;
        constexpr std::uintptr_t cascadeProjectionPositionOffset = 0xA0;
        constexpr std::uintptr_t cascadeCameraCropOffset = 0x214;
        constexpr std::uintptr_t executorDispatchVtableOffset = 0x160;
        constexpr float nativeProjectionHomogeneousTolerance = 1.0e-4F;
        constexpr float nativeProjectionDeterminantTolerance = 1.0e-18F;
        constexpr float projectionReconstructionAbsoluteTolerance = 1.0e-5F;
        constexpr float projectionReconstructionRelativeTolerance = 1.0e-6F;
        constexpr float normalizedProjectionMinimum = 0.0F;
        constexpr float normalizedProjectionMaximum = 1.0F;

        constexpr std::array<std::uint8_t, 18>
            directionalShadowRenderPrologue{
                0x48, 0x89, 0x5C, 0x24, 0x10,
                0x48, 0x89, 0x74, 0x24, 0x18,
                0x55, 0x57, 0x41, 0x54, 0x41, 0x56, 0x41, 0x57
            };
        constexpr std::array<std::uint8_t, 25> cascadeProducerIdentity{
            0x4C, 0x8B, 0xDC, 0x45, 0x89, 0x43, 0x18,
            0x55, 0x56, 0x41, 0x55,
            0x49, 0x8D, 0xAB, 0x38, 0xFB, 0xFF, 0xFF,
            0x48, 0x81, 0xEC, 0xB0, 0x05, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 10> cascadeSplitWriteIdentity{
            0xF3, 0x46, 0x0F, 0x11, 0xA4,
            0xB6, 0x40, 0x02, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 57> cascadeBoundsWriteIdentity{
            0xF3, 0x44, 0x0F, 0x11, 0xB4, 0xC6, 0x50, 0x02, 0x00, 0x00,
            0xF3, 0x0F, 0x11, 0xAC, 0xC6, 0x54, 0x02, 0x00, 0x00,
            0xF3, 0x44, 0x0F, 0x11, 0xA4, 0xC6, 0x58, 0x02, 0x00, 0x00,
            0xF3, 0x44, 0x0F, 0x11, 0xAC, 0xC6, 0x5C, 0x02, 0x00, 0x00,
            0xF3, 0x0F, 0x11, 0xB4, 0xC6, 0x60, 0x02, 0x00, 0x00,
            0xF3, 0x0F, 0x11, 0xA4, 0xC6, 0x64, 0x02, 0x00, 0x00
        };
        constexpr std::array<std::uint8_t, 43>
            cascadeCameraTransformWriteIdentity{
                0xF3, 0x41, 0x0F, 0x11, 0x47, 0x3C,
                0x0F, 0x28, 0x85, 0xA0, 0x01, 0x00, 0x00,
                0xF3, 0x45, 0x0F, 0x11, 0x5F, 0x30,
                0xF3, 0x45, 0x0F, 0x11, 0x67, 0x40,
                0xF3, 0x41, 0x0F, 0x11, 0x77, 0x34,
                0xF3, 0x45, 0x0F, 0x11, 0x47, 0x38,
                0xF3, 0x41, 0x0F, 0x11, 0x47, 0x44
            };
        constexpr std::array<std::uint8_t, 10>
            cascadeQuantizationWriteIdentity{
                0xF3, 0x42, 0x0F, 0x11, 0x8C,
                0x30, 0xE0, 0x00, 0x00, 0x00
            };
        constexpr std::array<std::uint8_t, 32>
            cascadeCameraCropWriteIdentity{
                0xF3, 0x0F, 0x11, 0xB8, 0x14, 0x02, 0x00, 0x00,
                0xF3, 0x0F, 0x11, 0x88, 0x18, 0x02, 0x00, 0x00,
                0xF3, 0x0F, 0x11, 0x80, 0x1C, 0x02, 0x00, 0x00,
                0xF3, 0x0F, 0x11, 0x90, 0x20, 0x02, 0x00, 0x00
            };
        // Raw Fallout4VR.exe 1.2.72.0 at 0x142932134..0x142932157.
        // The cascade caller loads entry +0x40 as the camera, passes the
        // entry itself as the output object, and invokes the retained native
        // camera/projection builder at 0x14286F350.
        constexpr std::array<std::uint8_t, 36>
            cascadeProjectionBuilderCallIdentity{
                0x48, 0x8B, 0x06,
                0x49, 0x8B, 0x5E, 0x40,
                0x48, 0x8B, 0xCE,
                0xFF, 0x50, 0x38,
                0x4C, 0x8D, 0x4C, 0x24, 0x30,
                0x4C, 0x8B, 0xC3,
                0x49, 0x8B, 0xD6,
                0x48, 0x8B, 0xCE,
                0x88, 0x44, 0x24, 0x20,
                0xE8, 0xF8, 0xD1, 0xF3, 0xFF
            };
        constexpr std::array<std::uint8_t, 5>
            originalCascadeProjectionBuilderCall{
                0xE8, 0xF8, 0xD1, 0xF3, 0xFF
            };
        constexpr std::size_t projectionBuilderCaptureCapacity = 16;
        // Raw 0x14286F420..0x14286F4A1. The retained builder copies three
        // xyz basis vectors from camera +0x70/+0x80/+0x90 before calling the
        // pure matrix helper.
        constexpr std::array<std::uint8_t, 130>
            cascadeProjectionBasisReadIdentity{
                0xF3, 0x41, 0x0F, 0x10, 0x48, 0x70,
                0xF3, 0x0F, 0x11, 0x44, 0x24, 0x78,
                0xF3, 0x41, 0x0F, 0x10, 0x40, 0x74,
                0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x60,
                0xF3, 0x41, 0x0F, 0x10, 0x48, 0x78,
                0xF3, 0x0F, 0x11, 0x44, 0x24, 0x64,
                0xF3, 0x41, 0x0F, 0x10, 0x80, 0x80, 0x00, 0x00, 0x00,
                0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x68,
                0xF3, 0x41, 0x0F, 0x10, 0x88, 0x84, 0x00, 0x00, 0x00,
                0xF3, 0x0F, 0x11, 0x44, 0x24, 0x40,
                0xF3, 0x41, 0x0F, 0x10, 0x80, 0x88, 0x00, 0x00, 0x00,
                0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x44,
                0xF3, 0x41, 0x0F, 0x10, 0x88, 0x90, 0x00, 0x00, 0x00,
                0xF3, 0x0F, 0x11, 0x44, 0x24, 0x48,
                0xF3, 0x41, 0x0F, 0x10, 0x80, 0x94, 0x00, 0x00, 0x00,
                0xF3, 0x0F, 0x11, 0x4C, 0x24, 0x50,
                0xF3, 0x41, 0x0F, 0x10, 0x88, 0x98, 0x00, 0x00, 0x00,
                0xF3, 0x0F, 0x11, 0x44, 0x24, 0x54,
                0x4C, 0x8D, 0x45, 0x90
            };
        // Raw 0x14286F5E7..0x14286F624. The first translation-dot-product
        // block reads camera +0xA0/+0xA4/+0xA8.
        constexpr std::array<std::uint8_t, 62>
            cascadeProjectionPositionReadIdentity{
                0xF3, 0x0F, 0x10, 0x54, 0x24, 0x50,
                0xF3, 0x0F, 0x10, 0x44, 0x24, 0x54,
                0xF3, 0x0F, 0x59, 0x93, 0xA0, 0x00, 0x00, 0x00,
                0xF3, 0x0F, 0x59, 0x83, 0xA4, 0x00, 0x00, 0x00,
                0xF3, 0x0F, 0x10, 0x4C, 0x24, 0x58,
                0xF3, 0x0F, 0x10, 0x5C, 0x24, 0x60,
                0xF3, 0x0F, 0x58, 0xD0,
                0xF3, 0x0F, 0x59, 0x8B, 0xA8, 0x00, 0x00, 0x00,
                0xF3, 0x0F, 0x10, 0x44, 0x24, 0x44,
                0xF3, 0x0F, 0x58, 0xD1
            };
        // Raw 0x14286F74E..0x14286F79C. These four stores publish the
        // builder's complete 4x4 native projection product at
        // entry +0x00..+0x3F before the camera pointer at entry +0x40.
        constexpr std::array<std::uint8_t, 79>
            cascadeProjectionStoreIdentity{
                0x0F, 0x29, 0x37,
                0x0F, 0x28, 0xCA,
                0x0F, 0xC6, 0xC2, 0x55,
                0x0F, 0xC6, 0xCA, 0xAA,
                0x41, 0x0F, 0x59, 0xC0,
                0x0F, 0xC6, 0xD2, 0x00,
                0x41, 0x0F, 0x28, 0x73, 0xF0,
                0x45, 0x0F, 0x28, 0x43, 0xD0,
                0x45, 0x0F, 0x28, 0x53, 0xB0,
                0x49, 0x8B, 0x5B, 0x10,
                0x0F, 0x58, 0xD8,
                0x0F, 0x29, 0x6F, 0x10,
                0x0F, 0x59, 0xD7,
                0x41, 0x0F, 0x28, 0x7B, 0xE0,
                0x41, 0x0F, 0x59, 0xC9,
                0x45, 0x0F, 0x28, 0x4B, 0xC0,
                0x0F, 0x29, 0x67, 0x20,
                0x0F, 0x58, 0xCA,
                0x0F, 0x58, 0xD9,
                0x0F, 0x29, 0x5F, 0x30
            };
        constexpr std::array<std::uint8_t, 8>
            threadedRendererPredicateIdentity{
                0x0F, 0xB6, 0x05, 0x41, 0xF1, 0xB3, 0x01, 0xC3
            };
        constexpr std::array<std::uint8_t, 33>
            immediateExecutionPredicateIdentity{
                0x80, 0x3D, 0x79, 0x7D, 0x09, 0x04, 0x00,
                0x74, 0x15,
                0x80, 0x3D, 0xD0, 0xCA, 0x13, 0x01, 0x00,
                0x74, 0x0C,
                0x80, 0x3D, 0x68, 0x7D, 0x09, 0x04, 0x00,
                0x75, 0x03, 0xB0, 0x01, 0xC3, 0x32, 0xC0, 0xC3
            };
        constexpr std::array<std::uint8_t, 8>
            secondaryCommandModeIdentity{
                0x0F, 0xB6, 0x05, 0x81, 0xCA, 0x13, 0x01, 0xC3
            };
        constexpr std::array<
            std::array<std::uint8_t, 5>,
            directionalShadowCallsiteCount>
            originalRenderCalls{{
                { 0xE8, 0xA2, 0x95, 0x0C, 0x00 },
                { 0xE8, 0xE7, 0x94, 0x0C, 0x00 },
                { 0xE8, 0x1A, 0x5D, 0x0C, 0x00 }
            }};
        constexpr std::array<
            std::array<std::uint8_t, 21>,
            directionalShadowCallsiteCount>
            renderCallsiteBoundaries{{
                {
                    0x8D, 0x15, 0xC1, 0x1D, 0x04, 0x04,
                    0x41, 0x80, 0xC1, 0x02,
                    0x44, 0x8B, 0xC7, 0x48, 0x8B, 0xCB,
                    0xE8, 0xA2, 0x95, 0x0C, 0x00
                },
                {
                    0x00, 0x00, 0x41, 0x0F, 0x94, 0xC1,
                    0x44, 0x8B, 0xC7, 0x48, 0x8B, 0xCB,
                    0x41, 0x80, 0xC1, 0x02,
                    0xE8, 0xE7, 0x94, 0x0C, 0x00
                },
                {
                    0x15, 0x3A, 0xE5, 0x03, 0x04,
                    0x41, 0x0F, 0x94, 0xC1,
                    0x48, 0x8B, 0xCF,
                    0x41, 0x80, 0xC1, 0x02,
                    0xE8, 0x1A, 0x5D, 0x0C, 0x00
                }
            }};

        using RenderDirectionalShadows = void (*)(
            std::uintptr_t,
            std::uintptr_t,
            std::uint32_t,
            std::uintptr_t);
        using BuildCascadeProjection = void (*)(
            std::uintptr_t,
            float*,
            std::uintptr_t,
            float*,
            std::uint8_t);
        using OutputMergerSetRenderTargets = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            UINT,
            ID3D11RenderTargetView* const*,
            ID3D11DepthStencilView*);
        using PixelShaderSetResources = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            UINT,
            UINT,
            ID3D11ShaderResourceView* const*);
        using PixelShaderSetSamplers = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            UINT,
            UINT,
            ID3D11SamplerState* const*);
        using CreatePixelShader = HRESULT(STDMETHODCALLTYPE*)(
            ID3D11Device*,
            const void*,
            SIZE_T,
            ID3D11ClassLinkage*,
            ID3D11PixelShader**);
        using PixelShaderSetShader = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            ID3D11PixelShader*,
            ID3D11ClassInstance* const*,
            UINT);
        using DrawIndexed = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            UINT,
            UINT,
            INT);
        using Draw = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            UINT,
            UINT);
        using DrawIndexedInstanced = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            UINT,
            UINT,
            UINT,
            INT,
            UINT);
        using DrawInstanced = void(STDMETHODCALLTYPE*)(
            ID3D11DeviceContext*,
            UINT,
            UINT,
            UINT,
            UINT);
        using RendererBytePredicate = std::uint8_t (*)();
        using Microsoft::WRL::ComPtr;

        struct DetourPatchIdentity
        {
            const void* patchAddress{};
            const void* destination{};
        };

        struct OutputMergerDetour
        {
            void* target{};
            OutputMergerSetRenderTargets original{};
            DetourPatchIdentity patch{};
            std::uint32_t contextTypeMask{};
            bool created{};
            bool activated{};
        };

        struct PixelShaderResourceDetour
        {
            void* target{};
            PixelShaderSetResources original{};
            DetourPatchIdentity patch{};
            std::uint32_t contextTypeMask{};
            bool created{};
            bool activated{};
        };

        struct PixelShaderSamplerDetour
        {
            void* target{};
            PixelShaderSetSamplers original{};
            DetourPatchIdentity patch{};
            std::uint32_t contextTypeMask{};
            bool created{};
            bool activated{};
        };

        struct PixelShaderCreationDetour
        {
            void* target{};
            CreatePixelShader original{};
            DetourPatchIdentity patch{};
            bool created{};
            bool activated{};
        };

        struct PixelShaderBindDetour
        {
            void* target{};
            PixelShaderSetShader original{};
            DetourPatchIdentity patch{};
            std::uint32_t contextTypeMask{};
            bool created{};
            bool activated{};
        };

        struct DrawIndexedDetour
        {
            void* target{};
            DrawIndexed original{};
            DetourPatchIdentity patch{};
            std::uint32_t contextTypeMask{};
            bool created{};
            bool activated{};
        };

        struct DrawDetour
        {
            void* target{};
            Draw original{};
            DetourPatchIdentity patch{};
            std::uint32_t contextTypeMask{};
            bool created{};
            bool activated{};
        };

        struct DrawIndexedInstancedDetour
        {
            void* target{};
            DrawIndexedInstanced original{};
            DetourPatchIdentity patch{};
            std::uint32_t contextTypeMask{};
            bool created{};
            bool activated{};
        };

        struct DrawInstancedDetour
        {
            void* target{};
            DrawInstanced original{};
            DetourPatchIdentity patch{};
            std::uint32_t contextTypeMask{};
            bool created{};
            bool activated{};
        };

        struct GroupObservation
        {
            bool readable{};
            std::uintptr_t group{};
            std::uintptr_t commandContext{};
            std::uintptr_t entries{};
            std::uint32_t cascadeMask{};
            std::uint32_t cascadeCount{};
            std::array<
                DirectionalShadowCascadeSnapshot,
                maximumDirectionalShadowCascades>
                cascades{};
        };

        struct DFLightProjectionReconstructionComparison
        {
            bool comparable{};
            bool finite{ true };
            bool withinTolerance{ true };
            std::uint32_t comparedCascadeMask{};
            std::size_t coefficientCount{};
            float maximumAbsoluteError{};
            float maximumToleranceRatio{};
            std::size_t worstEye{};
            std::size_t worstCascade{};
            std::size_t worstRow{};
            std::size_t worstColumn{};
            float worstReconstructed{};
            float worstCaptured{};
        };

        struct RetainedResource
        {
            ComPtr<IUnknown> identity;
            ComPtr<ID3D11ShaderResourceView> shaderResourceView;
            ComPtr<ID3D11ShaderResourceView> fullArrayShaderResourceView;
            DirectionalShadowResourceSnapshot observation{};
            std::uint64_t writeProducerSequence{};
            std::uint32_t writeSliceMask{};
            std::uint64_t completionOrder{};
        };

        struct RetainedDepthView
        {
            ComPtr<ID3D11DepthStencilView> view;
            std::size_t resourceIndex{};
            std::uint32_t sliceMask{};
        };

        struct ActiveDirectionalShadowScope
        {
            std::uint32_t sourceIndex{};
            const GroupObservation* group{};
        };

        struct ProjectionBuilderCapture final
        {
            std::uintptr_t outputEntry{};
            std::array<float, 16> nativeProjection{};
        };

        struct AtomicProjectionBuilderCapture final
        {
            std::atomic_flag writer = ATOMIC_FLAG_INIT;
            std::atomic<std::uintptr_t> outputEntry{};
            std::atomic<std::uint64_t> generation{};
            std::array<std::atomic<std::uint32_t>, 16> nativeProjection{};
        };

        std::mutex lifecycleMutex;
        std::mutex captureMutex;
        std::atomic<bool> installed{};
        std::atomic<bool> captureRequested{};
        std::atomic<bool> qualified{};
        std::atomic<bool> timedOut{};
        std::atomic<std::uint64_t> hookInvocations{};
        std::atomic<std::uint64_t> captureAttempts{};
        std::atomic<std::uint64_t> successfulCaptures{};
        std::atomic<std::uint64_t> scopedCaptures{};
        std::atomic<std::uint32_t> captureWindowCount{};
        std::atomic<bool> correlationRearmed{};
        std::atomic<bool> cascadeTransformContractVerified{};
        std::array<
            std::atomic<std::uint64_t>,
            directionalShadowSchedulingPathCount>
            schedulingPathCounts{};
        std::atomic<std::uint32_t> schedulingPathMask{};
        std::atomic<std::uint32_t> executorObservationPathMask{};
        std::atomic<bool> postRenderCascadeProjectionCaptured{};
        std::atomic<std::uint64_t> latestProducerSequence{};
        std::atomic<bool> outputMergerInstallAttempted{};
        std::atomic<bool> outputMergerDetourInstalled{};
        std::atomic<bool> outputMergerStrictPassThrough{};
        std::atomic<bool> outputMergerDispatchFailureLogged{};
        std::atomic<bool> pixelShaderResourceDetourInstalled{};
        std::atomic<bool> pixelShaderResourceWitnessEnabled{};
        std::atomic<bool> pixelShaderResourceDispatchFailureLogged{};
        std::atomic<bool> pixelShaderSamplerDetourInstalled{};
        std::atomic<bool> pixelShaderSamplerDispatchFailureLogged{};
        std::atomic<bool> pixelShaderCreationDetourInstalled{};
        std::atomic<bool> pixelShaderCreationDispatchFailureLogged{};
        std::atomic<bool> pixelShaderBindDetourInstalled{};
        std::atomic<bool> pixelShaderBindDispatchFailureLogged{};
        std::atomic<bool> drawIndexedDetourInstalled{};
        std::atomic<bool> drawIndexedDispatchFailureLogged{};
        std::atomic<bool> drawDetourInstalled{};
        std::atomic<bool> drawDispatchFailureLogged{};
        std::atomic<bool> drawIndexedInstancedDetourInstalled{};
        std::atomic<bool> drawIndexedInstancedDispatchFailureLogged{};
        std::atomic<bool> drawInstancedDetourInstalled{};
        std::atomic<bool> drawInstancedDispatchFailureLogged{};
        std::atomic<std::uint64_t> contextTypeDispatchFallbacks{};
        std::uintptr_t directionalShadowRenderTarget{};
        std::uintptr_t cascadeProjectionBuilderTarget{};
        std::uintptr_t cascadeProjectionBuilderCallsite{};
        std::array<std::uintptr_t, directionalShadowCallsiteCount>
            renderCallsites{};
        RenderDirectionalShadows originalDirectionalShadowRender{};
        BuildCascadeProjection originalCascadeProjectionBuilder{};
        runtime::ExecutableCallPatch cascadeProjectionBuilderPatch{};
        std::array<
            runtime::ExecutableCallPatch,
            directionalShadowCallsiteCount>
            callPatches{};
        std::array<
            AtomicProjectionBuilderCapture,
            projectionBuilderCaptureCapacity>
            projectionBuilderCaptures{};
        std::atomic<std::uint64_t> projectionBuilderCaptureCount{};
        std::atomic<std::uint64_t> projectionBuilderCaptureDrops{};
        std::atomic<std::uint64_t> projectionBuilderCaptureRejects{};
        std::array<RetainedResource, maximumDirectionalShadowResources>
            retainedResources{};
        std::size_t retainedResourceCount{};
        std::array<RetainedDepthView, maximumRetainedDepthViews>
            retainedDepthViews{};
        std::size_t retainedDepthViewCount{};
        std::uint64_t resourceCompletionOrder{};
        GroupObservation pendingCompletedGroup{};
        std::uint64_t pendingCompletedGroupSequence{};
        std::uint32_t pendingCompletedSourceIndex{};
        DirectionalShadowFrame publishedDirectionalShadowFrame{};
        std::atomic<bool> directionalShadowFrameTracking{};
        std::atomic<std::uint64_t> publishedDirectionalShadowFrameCount{};
        GroupObservation lastGroupObservation{};
        std::uint32_t lastSourceIndex{};
        std::array<OutputMergerDetour, outputMergerDetourCapacity>
            outputMergerDetours{};
        std::size_t outputMergerDetourCount{};
        std::array<PixelShaderResourceDetour,
            pixelShaderResourceDetourCapacity> pixelShaderResourceDetours{};
        std::size_t pixelShaderResourceDetourCount{};
        std::array<PixelShaderSamplerDetour,
            pixelShaderSamplerDetourCapacity> pixelShaderSamplerDetours{};
        std::size_t pixelShaderSamplerDetourCount{};
        PixelShaderCreationDetour pixelShaderCreationDetour{};
        std::array<PixelShaderBindDetour,
            pixelShaderBindDetourCapacity> pixelShaderBindDetours{};
        std::size_t pixelShaderBindDetourCount{};
        std::array<DrawIndexedDetour,
            drawIndexedDetourCapacity> drawIndexedDetours{};
        std::size_t drawIndexedDetourCount{};
        std::array<DrawDetour, drawDetourCapacity> drawDetours{};
        std::size_t drawDetourCount{};
        std::array<DrawIndexedInstancedDetour,
            drawIndexedInstancedDetourCapacity>
            drawIndexedInstancedDetours{};
        std::size_t drawIndexedInstancedDetourCount{};
        std::array<DrawInstancedDetour, drawInstancedDetourCapacity>
            drawInstancedDetours{};
        std::size_t drawInstancedDetourCount{};
        bool deferredContextCovered{};
        RendererBytePredicate threadedRendererPredicate{};
        RendererBytePredicate immediateExecutionPredicate{};
        RendererBytePredicate secondaryCommandMode{};
        bool lastThreadedRenderer{};
        bool lastImmediateExecutionEligible{};
        std::uint8_t lastSecondaryCommandMode{};
        bool minHookInitialized{};
        thread_local const ActiveDirectionalShadowScope*
            activeDirectionalShadowScope{};
        thread_local bool shadowResourceObservationSuppressed{};

        [[nodiscard]] bool isExecutableAddress(
            const void* address) noexcept;
        [[nodiscard]] bool addressBelongsToModule(
            const void* address,
            HMODULE expectedModule) noexcept;

        template <class Value>
        [[nodiscard]] bool readProcessValue(
            std::uintptr_t address,
            Value& value) noexcept
        {
            SIZE_T bytesRead{};
            return address != 0 &&
                ReadProcessMemory(
                    GetCurrentProcess(),
                    reinterpret_cast<const void*>(address),
                    &value,
                    sizeof(value),
                    &bytesRead) != FALSE &&
                bytesRead == sizeof(value);
        }

        [[nodiscard]] bool plausiblePointer(std::uintptr_t value) noexcept
        {
            return value >= 0x10000 &&
                value <= 0x00007FFFFFFFFFFFULL;
        }

        [[nodiscard]] bool isPopulatedNativeProjection(
            const std::array<float, 16>& values) noexcept;

        [[nodiscard]] bool normalizedProjectionBuilderCapture(
            const ProjectionBuilderCapture& capture) noexcept
        {
            return isPopulatedNativeProjection(capture.nativeProjection) &&
                capture.nativeProjection[12] >=
                    normalizedProjectionMinimum &&
                capture.nativeProjection[12] <=
                    normalizedProjectionMaximum &&
                capture.nativeProjection[13] >=
                    normalizedProjectionMinimum &&
                capture.nativeProjection[13] <=
                    normalizedProjectionMaximum;
        }

        template <std::size_t Size>
        void storeProjectionBuilderFloats(
            const float* source,
            std::array<std::atomic<std::uint32_t>, Size>& destination)
            noexcept
        {
            for (std::size_t index = 0; index < Size; ++index) {
                destination[index].store(
                    std::bit_cast<std::uint32_t>(source[index]),
                    std::memory_order_relaxed);
            }
        }

        template <std::size_t Size>
        void loadProjectionBuilderFloats(
            const std::array<std::atomic<std::uint32_t>, Size>& source,
            float* destination) noexcept
        {
            for (std::size_t index = 0; index < Size; ++index) {
                destination[index] = std::bit_cast<float>(
                    source[index].load(std::memory_order_relaxed));
            }
        }

        void publishProjectionBuilderCapture(
            const ProjectionBuilderCapture& capture) noexcept
        {
            if (!normalizedProjectionBuilderCapture(capture)) {
                projectionBuilderCaptureRejects.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }
            AtomicProjectionBuilderCapture* selected{};
            for (auto& slot : projectionBuilderCaptures) {
                const auto observed = slot.outputEntry.load(
                    std::memory_order_acquire);
                if (observed == capture.outputEntry) {
                    selected = std::addressof(slot);
                    break;
                }
                if (observed != 0) {
                    continue;
                }
                auto expected = std::uintptr_t{};
                if (slot.outputEntry.compare_exchange_strong(
                        expected,
                        capture.outputEntry,
                        std::memory_order_acq_rel,
                        std::memory_order_acquire)) {
                    selected = std::addressof(slot);
                    break;
                }
                if (expected == capture.outputEntry) {
                    selected = std::addressof(slot);
                    break;
                }
            }
            if (!selected || selected->writer.test_and_set(
                    std::memory_order_acquire)) {
                projectionBuilderCaptureDrops.fetch_add(
                    1,
                    std::memory_order_relaxed);
                return;
            }

            selected->generation.fetch_add(1, std::memory_order_acq_rel);
            storeProjectionBuilderFloats(
                capture.nativeProjection.data(),
                selected->nativeProjection);
            selected->generation.fetch_add(1, std::memory_order_release);
            selected->writer.clear(std::memory_order_release);
            projectionBuilderCaptureCount.fetch_add(
                1,
                std::memory_order_relaxed);
        }

        [[nodiscard]] bool acquireProjectionBuilderCapture(
            const std::uintptr_t outputEntry,
            ProjectionBuilderCapture& output) noexcept
        {
            output = {};
            for (const auto& slot : projectionBuilderCaptures) {
                if (slot.outputEntry.load(std::memory_order_acquire) !=
                    outputEntry) {
                    continue;
                }
                for (std::uint32_t attempt = 0; attempt < 3; ++attempt) {
                    const auto before = slot.generation.load(
                        std::memory_order_acquire);
                    if (before == 0 || (before & 1u) != 0) {
                        continue;
                    }
                    ProjectionBuilderCapture candidate;
                    candidate.outputEntry = outputEntry;
                    loadProjectionBuilderFloats(
                        slot.nativeProjection,
                        candidate.nativeProjection.data());
                    const auto after = slot.generation.load(
                        std::memory_order_acquire);
                    if (before == after && (after & 1u) == 0) {
                        output = candidate;
                        return true;
                    }
                }
                return false;
            }
            return false;
        }

        void hookCascadeProjectionBuilder(
            const std::uintptr_t object,
            float* outputEntry,
            const std::uintptr_t camera,
            float* projectionInput,
            const std::uint8_t mode) noexcept
        {
            ProjectionBuilderCapture capture{
                .outputEntry = reinterpret_cast<std::uintptr_t>(outputEntry)
            };
            if (originalCascadeProjectionBuilder) {
                originalCascadeProjectionBuilder(
                    object,
                    outputEntry,
                    camera,
                    projectionInput,
                    mode);
            }
            if (plausiblePointer(capture.outputEntry) &&
                readProcessValue(
                    capture.outputEntry,
                    capture.nativeProjection)) {
                publishProjectionBuilderCapture(capture);
            }
        }

        template <std::size_t Size>
        [[nodiscard]] bool finiteValues(
            const std::array<float, Size>& values) noexcept
        {
            for (const auto value : values) {
                if (!std::isfinite(value)) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] bool isPopulatedNativeProjection(
            const std::array<float, 16>& values) noexcept
        {
            if (!finiteValues(values) ||
                std::fabs(values[3]) > nativeProjectionHomogeneousTolerance ||
                std::fabs(values[7]) > nativeProjectionHomogeneousTolerance ||
                std::fabs(values[11]) > nativeProjectionHomogeneousTolerance ||
                std::fabs(values[15] - 1.0F) >
                    nativeProjectionHomogeneousTolerance) {
                return false;
            }

            const auto determinant =
                values[0] *
                    (values[5] * values[10] - values[6] * values[9]) -
                values[1] *
                    (values[4] * values[10] - values[6] * values[8]) +
                values[2] *
                    (values[4] * values[9] - values[5] * values[8]);
            return std::isfinite(determinant) &&
                std::fabs(determinant) >
                    nativeProjectionDeterminantTolerance;
        }

        [[nodiscard]] DFLightProjectionReconstructionComparison
            compareDFLightProjectionReconstruction(
                const GroupObservation& group,
                const DFLightShadowProjectionSnapshot& projection) noexcept
        {
            DFLightProjectionReconstructionComparison result;
            if (!projection.stable || !projection.producer.valid) {
                result.finite = false;
                result.withinTolerance = false;
                return result;
            }

            const auto pairedCascadeCount = (std::min)(
                static_cast<std::size_t>(group.cascadeCount),
                dFLightCascadeCount);
            for (std::size_t cascade = 0;
                 cascade < pairedCascadeCount;
                 ++cascade) {
                const auto& cascadeSnapshot = group.cascades[cascade];
                if (!cascadeSnapshot.active ||
                    !cascadeSnapshot.nativeProjectionPopulated) {
                    continue;
                }

                result.comparedCascadeMask |= 1u << cascade;
                const auto& nativeProjection =
                    cascadeSnapshot.nativeProjection;
                for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                    for (std::size_t row = 0;
                         row < dFLightMatrixRowCount;
                         ++row) {
                        const auto projectionScale =
                            nativeProjection[row * 5];
                        for (std::size_t column = 0;
                             column < dFLightMatrixColumnCount;
                             ++column) {
                            const auto reconstructed =
                                column < 3 ?
                                projectionScale *
                                    projection.producer.baseTransform[
                                        row * 4 + column] :
                                nativeProjection[12 + row] +
                                    projectionScale *
                                        projection.producer
                                            .sourceVectors[eye][row];
                            const auto captured =
                                projection.matrices[eye][cascade][row][column];
                            ++result.coefficientCount;
                            if (!std::isfinite(reconstructed) ||
                                !std::isfinite(captured)) {
                                result.finite = false;
                                result.withinTolerance = false;
                                continue;
                            }

                            const auto absoluteError =
                                std::fabs(reconstructed - captured);
                            const auto tolerance =
                                projectionReconstructionAbsoluteTolerance +
                                projectionReconstructionRelativeTolerance *
                                    (std::max)(
                                        std::fabs(reconstructed),
                                        std::fabs(captured));
                            const auto toleranceRatio =
                                absoluteError / tolerance;
                            if (toleranceRatio >
                                result.maximumToleranceRatio) {
                                result.maximumToleranceRatio = toleranceRatio;
                                result.worstEye = eye;
                                result.worstCascade = cascade;
                                result.worstRow = row;
                                result.worstColumn = column;
                                result.worstReconstructed = reconstructed;
                                result.worstCaptured = captured;
                            }
                            result.maximumAbsoluteError = (std::max)(
                                result.maximumAbsoluteError,
                                absoluteError);
                            if (absoluteError > tolerance) {
                                result.withinTolerance = false;
                            }
                        }
                    }
                }
            }

            result.comparable = result.coefficientCount != 0;
            if (!result.comparable) {
                result.withinTolerance = false;
            }
            return result;
        }

        [[nodiscard]] bool orderedLightSpaceBounds(
            const std::array<float, 6>& bounds) noexcept
        {
            return bounds[0] <= bounds[3] &&
                bounds[1] <= bounds[4] &&
                bounds[2] <= bounds[5];
        }

        void observeExecutorIdentity(
            std::uintptr_t object,
            DirectionalShadowExecutorSnapshot& output) noexcept
        {
            output = {};
            output.object = object;
            if (!plausiblePointer(object) ||
                !readProcessValue(object, output.vtable) ||
                !plausiblePointer(output.vtable) ||
                output.vtable >
                    (std::numeric_limits<std::uintptr_t>::max)() -
                        executorDispatchVtableOffset ||
                !readProcessValue(
                    output.vtable + executorDispatchVtableOffset,
                    output.dispatchTarget) ||
                !plausiblePointer(output.dispatchTarget)) {
                return;
            }

            output.readable = true;
            output.dispatchExecutable = isExecutableAddress(
                reinterpret_cast<const void*>(output.dispatchTarget));
            output.dispatchOwnedByExecutable = addressBelongsToModule(
                reinterpret_cast<const void*>(output.dispatchTarget),
                GetModuleHandleW(nullptr));
        }

        [[nodiscard]] ComPtr<IUnknown> identity(IUnknown* value) noexcept
        {
            ComPtr<IUnknown> result;
            if (value) {
                (void)value->QueryInterface(
                    IID_PPV_ARGS(result.GetAddressOf()));
            }
            return result;
        }

        [[nodiscard]] bool validDirectionalShadowFrameResource(
            const RetainedResource& resource,
            const GroupObservation& group) noexcept
        {
            return group.readable && group.cascadeMask == 0x3u &&
                group.cascadeCount >= 2u &&
                resource.fullArrayShaderResourceView &&
                resource.observation.fullArrayShaderResourceViewCreated &&
                resource.observation.width == 8192u &&
                resource.observation.height == 8192u &&
                resource.observation.textureFormat ==
                    DXGI_FORMAT_R16_TYPELESS &&
                resource.observation.shaderResourceFormat ==
                    DXGI_FORMAT_R16_UNORM &&
                resource.observation.sampleCount == 1u &&
                resource.observation.textureArraySize >= 2u &&
                (resource.observation.bindFlags &
                    D3D11_BIND_SHADER_RESOURCE) != 0;
        }

        void tryPublishDirectionalShadowFrameLocked(
            const std::uint64_t producerSequence) noexcept
        {
            if (producerSequence == 0 ||
                pendingCompletedGroupSequence != producerSequence ||
                pendingCompletedGroup.cascadeMask != 0x3u ||
                pendingCompletedGroup.cascadeCount < 2u) {
                return;
            }

            const RetainedResource* selected{};
            std::size_t selectedIndex{
                (std::numeric_limits<std::size_t>::max)()
            };
            for (std::size_t index = 0;
                 index < retainedResourceCount;
                 ++index) {
                const auto& candidate = retainedResources[index];
                if (candidate.writeProducerSequence != producerSequence ||
                    (candidate.writeSliceMask &
                        pendingCompletedGroup.cascadeMask) !=
                        pendingCompletedGroup.cascadeMask ||
                    !validDirectionalShadowFrameResource(
                        candidate,
                        pendingCompletedGroup) ||
                    (selected && candidate.completionOrder <=
                        selected->completionOrder)) {
                    continue;
                }
                selected = &candidate;
                selectedIndex = index;
            }
            if (!selected) {
                return;
            }

            DirectionalShadowFrame frame{
                .valid = true,
                .producerSequence = producerSequence,
                .resourceCompletionOrder = selected->completionOrder,
                .resourceIndex = selectedIndex,
                .producerSourceIndex = pendingCompletedSourceIndex,
                .cascadeMask = pendingCompletedGroup.cascadeMask,
                .cascadeCount = 2u,
                .width = selected->observation.width,
                .height = selected->observation.height,
                .arraySize = selected->observation.textureArraySize,
                .producerGroup = pendingCompletedGroup.group,
                .producerEntries = pendingCompletedGroup.entries,
                .resourceIdentity = selected->observation.identity,
                .cascades = pendingCompletedGroup.cascades,
                .shadowView = selected->fullArrayShaderResourceView
            };
            publishedDirectionalShadowFrame = std::move(frame);
            publishedDirectionalShadowFrameCount.fetch_add(
                1,
                std::memory_order_relaxed);
            directionalShadowFrameTracking.store(
                true,
                std::memory_order_release);
        }

        void noteDirectionalShadowResourceWriteLocked(
            RetainedResource& resource,
            const std::uint64_t producerSequence,
            const std::uint32_t sliceMask) noexcept
        {
            if (producerSequence == 0 || sliceMask == 0) {
                return;
            }
            if (resource.writeProducerSequence != producerSequence) {
                resource.writeProducerSequence = producerSequence;
                resource.writeSliceMask = 0;
            }
            const auto previousMask = resource.writeSliceMask;
            resource.writeSliceMask |= sliceMask;
            if (resource.writeSliceMask != previousMask) {
                resource.completionOrder = ++resourceCompletionOrder;
            }
            tryPublishDirectionalShadowFrameLocked(producerSequence);
        }

        void retainDirectionalShadowDepthViewLocked(
            ID3D11DepthStencilView* view,
            const std::size_t resourceIndex,
            const std::uint32_t sliceMask) noexcept
        {
            if (!view || resourceIndex >= retainedResourceCount ||
                sliceMask == 0) {
                return;
            }
            for (std::size_t index = 0;
                 index < retainedDepthViewCount;
                 ++index) {
                if (retainedDepthViews[index].view.Get() == view) {
                    retainedDepthViews[index].resourceIndex = resourceIndex;
                    retainedDepthViews[index].sliceMask = sliceMask;
                    return;
                }
            }
            if (retainedDepthViewCount >= retainedDepthViews.size()) {
                return;
            }
            retainedDepthViews[retainedDepthViewCount++] = {
                .view = view,
                .resourceIndex = resourceIndex,
                .sliceMask = sliceMask
            };
        }

        [[nodiscard]] bool trackKnownDirectionalShadowDepthView(
            ID3D11DepthStencilView* view) noexcept
        {
            if (!view) {
                return false;
            }
            const auto producerSequence = latestProducerSequence.load(
                std::memory_order_acquire);
            std::scoped_lock lock(captureMutex);
            for (std::size_t index = 0;
                 index < retainedDepthViewCount;
                 ++index) {
                const auto& retainedView = retainedDepthViews[index];
                if (retainedView.view.Get() != view ||
                    retainedView.resourceIndex >= retainedResourceCount) {
                    continue;
                }
                noteDirectionalShadowResourceWriteLocked(
                    retainedResources[retainedView.resourceIndex],
                    producerSequence,
                    retainedView.sliceMask);
                return true;
            }
            return false;
        }

        [[nodiscard]] bool observeGroup(
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            GroupObservation& output) noexcept
        {
            output = {};
            output.group = group;
            output.commandContext = commandContext;
            output.cascadeMask = cascadeMask;
            if (!plausiblePointer(group)) {
                return false;
            }

            if (!readProcessValue(
                    group + cascadeCountOffset,
                    output.cascadeCount) ||
                !readProcessValue(
                    group + cascadeEntriesOffset,
                    output.entries) ||
                output.cascadeCount == 0 ||
                output.cascadeCount > maximumDirectionalShadowCascades ||
                !plausiblePointer(output.entries)) {
                return false;
            }

            constexpr auto maximumEntryAdvance =
                cascadeEntryStride * (maximumDirectionalShadowCascades - 1);
            if (output.entries >
                (std::numeric_limits<std::uintptr_t>::max)() -
                    maximumEntryAdvance) {
                return false;
            }

            for (std::uint32_t index = 0;
                 index < output.cascadeCount;
                 ++index) {
                const auto entry = output.entries +
                    static_cast<std::uintptr_t>(index) *
                        cascadeEntryStride;
                auto& cascade = output.cascades[index];
                cascade.active = index < 32 &&
                    (cascadeMask & (1u << index)) != 0;
                std::uintptr_t primaryExecutor{};
                std::uintptr_t secondaryExecutor{};
                const auto ownerDataReadable =
                    readProcessValue(
                        group + cascadeSplitDistanceOffset +
                            static_cast<std::uintptr_t>(index) *
                                sizeof(float),
                        cascade.splitDistance) &&
                    readProcessValue(
                        group + cascadeLightSpaceBoundsOffset +
                            static_cast<std::uintptr_t>(index) *
                                cascadeLightSpaceBoundsStride,
                        cascade.lightSpaceBounds);
                const auto entryDataReadable =
                    readProcessValue(
                        entry + cascadeNativeProjectionOffset,
                        cascade.nativeProjection) &&
                    readProcessValue(
                        entry + cascadeCameraOffset,
                        cascade.camera) &&
                    readProcessValue(
                        entry + cascadeTransformedVector0Offset,
                        cascade.transformedVector0) &&
                    readProcessValue(
                        entry + cascadeTransformedVector1Offset,
                        cascade.transformedVector1) &&
                    readProcessValue(
                        entry + cascadeTexelScaleOffset,
                        cascade.texelScale) &&
                    readProcessValue(
                        entry + cascadeQuantizationDivisorOffset,
                        cascade.quantizationDivisor) &&
                    readProcessValue(
                        entry + cascadeQuantizedBoundsOffset,
                        cascade.quantizedBounds);
                ProjectionBuilderCapture builderCapture;
                cascade.projectionBuilderCaptured =
                    acquireProjectionBuilderCapture(
                        entry,
                        builderCapture);
                if (cascade.projectionBuilderCaptured) {
                    cascade.nativeProjection =
                        builderCapture.nativeProjection;
                }
                const auto cameraDataReadable =
                    entryDataReadable &&
                    plausiblePointer(cascade.camera) &&
                    readProcessValue(
                        cascade.camera + cascadeCameraTransformOffset,
                        cascade.lightTransform) &&
                    readProcessValue(
                        cascade.camera + cascadeCameraPositionOffset,
                        cascade.lightPosition) &&
                    readProcessValue(
                        cascade.camera + cascadeCameraCropOffset,
                        cascade.cropLimits);
                auto builderDataReadable = entryDataReadable &&
                    plausiblePointer(cascade.camera);
                for (std::size_t basis = 0;
                     basis < cascade.builderBasis.size();
                     ++basis) {
                    builderDataReadable = builderDataReadable &&
                        readProcessValue(
                            cascade.camera +
                                cascadeProjectionBasisOffset +
                                basis * cascadeProjectionBasisStride,
                            cascade.builderBasis[basis]);
                }
                builderDataReadable = builderDataReadable &&
                    readProcessValue(
                        cascade.camera + cascadeProjectionPositionOffset,
                        cascade.builderPosition);

                cascade.splitFinite = ownerDataReadable &&
                    std::isfinite(cascade.splitDistance);
                cascade.lightSpaceBoundsFinite = ownerDataReadable &&
                    finiteValues(cascade.lightSpaceBounds);
                cascade.lightSpaceBoundsOrdered =
                    cascade.lightSpaceBoundsFinite &&
                    orderedLightSpaceBounds(cascade.lightSpaceBounds);
                cascade.nativeProjectionFinite = entryDataReadable &&
                    finiteValues(cascade.nativeProjection);
                cascade.nativeProjectionPopulated =
                    cascade.nativeProjectionFinite &&
                    isPopulatedNativeProjection(cascade.nativeProjection);
                cascade.builderBasisFinite = builderDataReadable &&
                    std::all_of(
                        cascade.builderBasis.begin(),
                        cascade.builderBasis.end(),
                        [](const auto& basis) {
                            return finiteValues(basis);
                        });
                cascade.builderPositionFinite = builderDataReadable &&
                    finiteValues(cascade.builderPosition);
                cascade.transformFinite = cameraDataReadable &&
                    finiteValues(cascade.lightTransform);
                cascade.positionFinite = cameraDataReadable &&
                    finiteValues(cascade.lightPosition);
                cascade.cropFinite = cameraDataReadable &&
                    finiteValues(cascade.cropLimits);
                cascade.transformedVectorsFinite = entryDataReadable &&
                    finiteValues(cascade.transformedVector0) &&
                    finiteValues(cascade.transformedVector1);
                cascade.readable = ownerDataReadable &&
                    cameraDataReadable &&
                    cascade.splitFinite &&
                    cascade.lightSpaceBoundsFinite &&
                    cascade.nativeProjectionFinite &&
                    cascade.builderBasisFinite &&
                    cascade.builderPositionFinite &&
                    cascade.transformFinite &&
                    cascade.positionFinite &&
                    cascade.cropFinite &&
                    cascade.transformedVectorsFinite &&
                    std::isfinite(cascade.texelScale);
                if (readProcessValue(
                        entry + cascadePrimaryExecutorOffset,
                        primaryExecutor)) {
                    observeExecutorIdentity(
                        primaryExecutor,
                        cascade.primaryExecutor);
                }
                if (readProcessValue(
                        entry + cascadeSecondaryExecutorOffset,
                        secondaryExecutor)) {
                    observeExecutorIdentity(
                        secondaryExecutor,
                        cascade.secondaryExecutor);
                }
            }

            output.readable = true;
            return true;
        }

        void logCascadeTransformObservation(
            const char* context,
            std::uint32_t index,
            const DirectionalShadowCascadeSnapshot& cascade) noexcept
        {
            logging::info(
                "Directional-shadow cascade transform [{}:{}]: active={}, readable={}, validity=[split={},bounds={},ordered={},nativeProjectionFinite={},nativeProjectionPopulated={},builderCaptured={},builderBasis={},builderPosition={},nodeMatrix={},nodePosition={},crop={},vectors={}], camera=0x{:X}, split={}, lightBounds=[{},{},{},{},{},{}], nodePosition=[{},{},{}], crop=[{},{},{},{}], texelScale={}, quantizer={}, quantized=[{},{},{},{}].",
                context ? context : "unknown",
                index,
                cascade.active,
                cascade.readable,
                cascade.splitFinite,
                cascade.lightSpaceBoundsFinite,
                cascade.lightSpaceBoundsOrdered,
                cascade.nativeProjectionFinite,
                cascade.nativeProjectionPopulated,
                cascade.projectionBuilderCaptured,
                cascade.builderBasisFinite,
                cascade.builderPositionFinite,
                cascade.transformFinite,
                cascade.positionFinite,
                cascade.cropFinite,
                cascade.transformedVectorsFinite,
                cascade.camera,
                cascade.splitDistance,
                cascade.lightSpaceBounds[0],
                cascade.lightSpaceBounds[1],
                cascade.lightSpaceBounds[2],
                cascade.lightSpaceBounds[3],
                cascade.lightSpaceBounds[4],
                cascade.lightSpaceBounds[5],
                cascade.lightPosition[0],
                cascade.lightPosition[1],
                cascade.lightPosition[2],
                cascade.cropLimits[0],
                cascade.cropLimits[1],
                cascade.cropLimits[2],
                cascade.cropLimits[3],
                cascade.texelScale,
                cascade.quantizationDivisor,
                cascade.quantizedBounds[0],
                cascade.quantizedBounds[1],
                cascade.quantizedBounds[2],
                cascade.quantizedBounds[3]);
            logging::info(
                "Directional-shadow cascade projection builder input [{}:{}]: basis=[[{},{},{}],[{},{},{}],[{},{},{}]], position=[{},{},{}].",
                context ? context : "unknown",
                index,
                cascade.builderBasis[0][0],
                cascade.builderBasis[0][1],
                cascade.builderBasis[0][2],
                cascade.builderBasis[1][0],
                cascade.builderBasis[1][1],
                cascade.builderBasis[1][2],
                cascade.builderBasis[2][0],
                cascade.builderBasis[2][1],
                cascade.builderBasis[2][2],
                cascade.builderPosition[0],
                cascade.builderPosition[1],
                cascade.builderPosition[2]);
            logging::info(
                "Directional-shadow cascade native projection [{}:{}]: rows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]].",
                context ? context : "unknown",
                index,
                cascade.nativeProjection[0],
                cascade.nativeProjection[1],
                cascade.nativeProjection[2],
                cascade.nativeProjection[3],
                cascade.nativeProjection[4],
                cascade.nativeProjection[5],
                cascade.nativeProjection[6],
                cascade.nativeProjection[7],
                cascade.nativeProjection[8],
                cascade.nativeProjection[9],
                cascade.nativeProjection[10],
                cascade.nativeProjection[11],
                cascade.nativeProjection[12],
                cascade.nativeProjection[13],
                cascade.nativeProjection[14],
                cascade.nativeProjection[15]);
            logging::info(
                "Directional-shadow cascade matrix [{}:{}]: rows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]], transformed=[{},{},{},{}]/[{},{},{},{}].",
                context ? context : "unknown",
                index,
                cascade.lightTransform[0],
                cascade.lightTransform[1],
                cascade.lightTransform[2],
                cascade.lightTransform[3],
                cascade.lightTransform[4],
                cascade.lightTransform[5],
                cascade.lightTransform[6],
                cascade.lightTransform[7],
                cascade.lightTransform[8],
                cascade.lightTransform[9],
                cascade.lightTransform[10],
                cascade.lightTransform[11],
                cascade.transformedVector0[0],
                cascade.transformedVector0[1],
                cascade.transformedVector0[2],
                cascade.transformedVector0[3],
                cascade.transformedVector1[0],
                cascade.transformedVector1[1],
                cascade.transformedVector1[2],
                cascade.transformedVector1[3]);
        }

        [[nodiscard]] bool depthExtent(
            const D3D11_TEXTURE2D_DESC& texture,
            const D3D11_DEPTH_STENCIL_VIEW_DESC& view,
            std::uint32_t& width,
            std::uint32_t& height) noexcept
        {
            std::uint32_t mip{};
            switch (view.ViewDimension) {
            case D3D11_DSV_DIMENSION_TEXTURE2D:
                mip = view.Texture2D.MipSlice;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DARRAY:
                if (view.Texture2DArray.ArraySize == 0) {
                    return false;
                }
                mip = view.Texture2DArray.MipSlice;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMS:
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY:
                if (view.Texture2DMSArray.ArraySize == 0) {
                    return false;
                }
                break;
            default:
                return false;
            }
            if (mip >= texture.MipLevels || mip >= 32) {
                return false;
            }
            width = (std::max)(1u, texture.Width >> mip);
            height = (std::max)(1u, texture.Height >> mip);
            return true;
        }

        [[nodiscard]] DXGI_FORMAT shaderResourceFormat(
            DXGI_FORMAT textureFormat,
            DXGI_FORMAT viewFormat) noexcept
        {
            switch (viewFormat) {
            case DXGI_FORMAT_D16_UNORM:
                return DXGI_FORMAT_R16_UNORM;
            case DXGI_FORMAT_D24_UNORM_S8_UINT:
                return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            case DXGI_FORMAT_D32_FLOAT:
                return DXGI_FORMAT_R32_FLOAT;
            case DXGI_FORMAT_D32_FLOAT_S8X24_UINT:
                return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            default:
                break;
            }

            switch (textureFormat) {
            case DXGI_FORMAT_R16_TYPELESS:
                return DXGI_FORMAT_R16_UNORM;
            case DXGI_FORMAT_R24G8_TYPELESS:
                return DXGI_FORMAT_R24_UNORM_X8_TYPELESS;
            case DXGI_FORMAT_R32_TYPELESS:
                return DXGI_FORMAT_R32_FLOAT;
            case DXGI_FORMAT_R32G8X24_TYPELESS:
                return DXGI_FORMAT_R32_FLOAT_X8X24_TYPELESS;
            default:
                return DXGI_FORMAT_UNKNOWN;
            }
        }

        [[nodiscard]] HRESULT createDepthShaderResourceView(
            ID3D11Device* device,
            ID3D11Texture2D* texture,
            const D3D11_TEXTURE2D_DESC& textureDescription,
            const D3D11_DEPTH_STENCIL_VIEW_DESC& viewDescription,
            DXGI_FORMAT format,
            bool fullArray,
            ComPtr<ID3D11ShaderResourceView>& output) noexcept
        {
            if (!device || !texture || format == DXGI_FORMAT_UNKNOWN ||
                (textureDescription.BindFlags &
                    D3D11_BIND_SHADER_RESOURCE) == 0) {
                return E_NOINTERFACE;
            }

            D3D11_SHADER_RESOURCE_VIEW_DESC description{};
            description.Format = format;
            switch (viewDescription.ViewDimension) {
            case D3D11_DSV_DIMENSION_TEXTURE2D:
                description.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2D;
                description.Texture2D.MostDetailedMip =
                    viewDescription.Texture2D.MipSlice;
                description.Texture2D.MipLevels = 1;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMS:
                description.ViewDimension = D3D11_SRV_DIMENSION_TEXTURE2DMS;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DARRAY:
                if (viewDescription.Texture2DArray.ArraySize == 0 ||
                    textureDescription.ArraySize == 0) {
                    return E_INVALIDARG;
                }
                description.ViewDimension =
                    D3D11_SRV_DIMENSION_TEXTURE2DARRAY;
                description.Texture2DArray.MostDetailedMip =
                    viewDescription.Texture2DArray.MipSlice;
                description.Texture2DArray.MipLevels = 1;
                description.Texture2DArray.FirstArraySlice =
                    fullArray ? 0u :
                        viewDescription.Texture2DArray.FirstArraySlice;
                description.Texture2DArray.ArraySize =
                    fullArray ? textureDescription.ArraySize :
                        viewDescription.Texture2DArray.ArraySize;
                break;
            case D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY:
                if (viewDescription.Texture2DMSArray.ArraySize == 0 ||
                    textureDescription.ArraySize == 0) {
                    return E_INVALIDARG;
                }
                description.ViewDimension =
                    D3D11_SRV_DIMENSION_TEXTURE2DMSARRAY;
                description.Texture2DMSArray.FirstArraySlice =
                    fullArray ? 0u :
                        viewDescription.Texture2DMSArray.FirstArraySlice;
                description.Texture2DMSArray.ArraySize =
                    fullArray ? textureDescription.ArraySize :
                        viewDescription.Texture2DMSArray.ArraySize;
                break;
            default:
                return E_INVALIDARG;
            }
            return device->CreateShaderResourceView(
                texture,
                &description,
                output.GetAddressOf());
        }

        [[nodiscard]] std::uint32_t observedArraySliceMask(
            const D3D11_TEXTURE2D_DESC& texture,
            const D3D11_DEPTH_STENCIL_VIEW_DESC& view) noexcept
        {
            std::uint32_t firstSlice{};
            std::uint32_t sliceCount{ 1 };
            if (view.ViewDimension ==
                D3D11_DSV_DIMENSION_TEXTURE2DARRAY) {
                firstSlice = view.Texture2DArray.FirstArraySlice;
                sliceCount = view.Texture2DArray.ArraySize;
            } else if (view.ViewDimension ==
                D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY) {
                firstSlice = view.Texture2DMSArray.FirstArraySlice;
                sliceCount = view.Texture2DMSArray.ArraySize;
            }

            const auto trackedSliceCount = (std::min)(
                texture.ArraySize,
                std::uint32_t{ 32 });
            if (sliceCount == 0 || firstSlice >= trackedSliceCount) {
                return 0;
            }
            const auto boundedCount = (std::min)(
                sliceCount,
                trackedSliceCount - firstSlice);
            const auto lowBits = boundedCount == 32 ?
                (std::numeric_limits<std::uint32_t>::max)() :
                (std::uint32_t{ 1 } << boundedCount) - 1;
            return lowBits << firstSlice;
        }

        [[nodiscard]] bool isExecutableAddress(const void* address) noexcept
        {
            MEMORY_BASIC_INFORMATION information{};
            if (!address || VirtualQuery(
                    address,
                    &information,
                    sizeof(information)) != sizeof(information) ||
                information.State != MEM_COMMIT ||
                (information.Protect &
                    (PAGE_GUARD | PAGE_NOACCESS)) != 0) {
                return false;
            }
            const auto protection = information.Protect & 0xFFu;
            return protection == PAGE_EXECUTE ||
                protection == PAGE_EXECUTE_READ ||
                protection == PAGE_EXECUTE_READWRITE ||
                protection == PAGE_EXECUTE_WRITECOPY;
        }

        [[nodiscard]] bool addressBelongsToModule(
            const void* address,
            HMODULE expectedModule) noexcept
        {
            HMODULE owner{};
            return address && expectedModule &&
                GetModuleHandleExA(
                    GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS |
                        GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
                    reinterpret_cast<LPCSTR>(address),
                    &owner) != FALSE &&
                owner == expectedModule;
        }

        [[nodiscard]] bool captureMinHookPatchIdentity(
            const void* target,
            DetourPatchIdentity& identity) noexcept
        {
            identity = {};
            const auto entryAddress =
                reinterpret_cast<std::uintptr_t>(target);
            std::array<std::uint8_t, 2> entry{};
            if (!runtime::readProcessBytes(entryAddress, entry)) {
                return false;
            }

            auto patchAddress = entryAddress;
            if (entry[0] == 0xEB) {
                std::int8_t shortDisplacement{};
                std::memcpy(
                    &shortDisplacement,
                    entry.data() + 1,
                    sizeof(shortDisplacement));
                if (shortDisplacement != -7 || entryAddress < 5) {
                    return false;
                }
                patchAddress -= 5;
            }

            std::array<std::uint8_t, 5> patch{};
            if (!runtime::readProcessBytes(patchAddress, patch) ||
                patch[0] != 0xE9) {
                return false;
            }
            std::int32_t displacement{};
            std::memcpy(
                &displacement,
                patch.data() + 1,
                sizeof(displacement));
            const auto destinationAddress = runtime::relativeCallTarget(
                patchAddress,
                displacement);
            const auto* destination =
                reinterpret_cast<const void*>(destinationAddress);
            if (!isExecutableAddress(destination)) {
                return false;
            }
            identity = {
                .patchAddress = reinterpret_cast<const void*>(patchAddress),
                .destination = destination
            };
            return true;
        }

        [[nodiscard]] bool outputMergerDetourPatchesOwned() noexcept
        {
            if (outputMergerDetourCount == 0 ||
                pixelShaderResourceDetourCount == 0 ||
                pixelShaderSamplerDetourCount == 0 ||
                !pixelShaderCreationDetour.target ||
                pixelShaderBindDetourCount == 0 ||
                drawIndexedDetourCount == 0 ||
                drawDetourCount == 0 ||
                drawIndexedInstancedDetourCount == 0 ||
                drawInstancedDetourCount == 0) {
                return false;
            }
            {
                DetourPatchIdentity current{};
                if (!pixelShaderCreationDetour.patch.patchAddress ||
                    !pixelShaderCreationDetour.patch.destination ||
                    !captureMinHookPatchIdentity(
                        pixelShaderCreationDetour.target,
                        current) ||
                    current.patchAddress !=
                        pixelShaderCreationDetour.patch.patchAddress ||
                    current.destination !=
                        pixelShaderCreationDetour.patch.destination) {
                    return false;
                }
            }
            for (std::size_t index = 0;
                 index < pixelShaderBindDetourCount;
                 ++index) {
                const auto& detour = pixelShaderBindDetours[index];
                DetourPatchIdentity current{};
                if (!detour.target || !detour.patch.patchAddress ||
                    !detour.patch.destination ||
                    !captureMinHookPatchIdentity(detour.target, current) ||
                    current.patchAddress != detour.patch.patchAddress ||
                    current.destination != detour.patch.destination) {
                    return false;
                }
            }
            for (std::size_t index = 0;
                 index < drawIndexedDetourCount;
                 ++index) {
                const auto& detour = drawIndexedDetours[index];
                DetourPatchIdentity current{};
                if (!detour.target || !detour.patch.patchAddress ||
                    !detour.patch.destination ||
                    !captureMinHookPatchIdentity(detour.target, current) ||
                    current.patchAddress != detour.patch.patchAddress ||
                    current.destination != detour.patch.destination) {
                    return false;
                }
            }
            for (std::size_t index = 0;
                 index < drawDetourCount;
                 ++index) {
                const auto& detour = drawDetours[index];
                DetourPatchIdentity current{};
                if (!detour.target || !detour.patch.patchAddress ||
                    !detour.patch.destination ||
                    !captureMinHookPatchIdentity(detour.target, current) ||
                    current.patchAddress != detour.patch.patchAddress ||
                    current.destination != detour.patch.destination) {
                    return false;
                }
            }
            for (std::size_t index = 0;
                 index < drawIndexedInstancedDetourCount;
                 ++index) {
                const auto& detour = drawIndexedInstancedDetours[index];
                DetourPatchIdentity current{};
                if (!detour.target || !detour.patch.patchAddress ||
                    !detour.patch.destination ||
                    !captureMinHookPatchIdentity(detour.target, current) ||
                    current.patchAddress != detour.patch.patchAddress ||
                    current.destination != detour.patch.destination) {
                    return false;
                }
            }
            for (std::size_t index = 0;
                 index < drawInstancedDetourCount;
                 ++index) {
                const auto& detour = drawInstancedDetours[index];
                DetourPatchIdentity current{};
                if (!detour.target || !detour.patch.patchAddress ||
                    !detour.patch.destination ||
                    !captureMinHookPatchIdentity(detour.target, current) ||
                    current.patchAddress != detour.patch.patchAddress ||
                    current.destination != detour.patch.destination) {
                    return false;
                }
            }
            for (std::size_t index = 0;
                 index < outputMergerDetourCount;
                 ++index) {
                const auto& detour = outputMergerDetours[index];
                DetourPatchIdentity current{};
                if (!detour.target || !detour.patch.patchAddress ||
                    !detour.patch.destination ||
                    !captureMinHookPatchIdentity(
                        detour.target,
                        current) ||
                    current.patchAddress != detour.patch.patchAddress ||
                    current.destination != detour.patch.destination) {
                    return false;
                }
            }
            for (std::size_t index = 0;
                 index < pixelShaderResourceDetourCount;
                 ++index) {
                const auto& detour = pixelShaderResourceDetours[index];
                DetourPatchIdentity current{};
                if (!detour.target || !detour.patch.patchAddress ||
                    !detour.patch.destination ||
                    !captureMinHookPatchIdentity(detour.target, current) ||
                    current.patchAddress != detour.patch.patchAddress ||
                    current.destination != detour.patch.destination) {
                    return false;
                }
            }
            for (std::size_t index = 0;
                 index < pixelShaderSamplerDetourCount;
                 ++index) {
                const auto& detour = pixelShaderSamplerDetours[index];
                DetourPatchIdentity current{};
                if (!detour.target || !detour.patch.patchAddress ||
                    !detour.patch.destination ||
                    !captureMinHookPatchIdentity(detour.target, current) ||
                    current.patchAddress != detour.patch.patchAddress ||
                    current.destination != detour.patch.destination) {
                    return false;
                }
            }
            return true;
        }

        [[nodiscard]] const char* minHookStatusName(
            MH_STATUS status) noexcept
        {
            const auto* name = MH_StatusToString(status);
            return name ? name : "MH_UNKNOWN_STATUS";
        }

        void clearOutputMergerDetourState() noexcept
        {
            outputMergerDetours = {};
            outputMergerDetourCount = 0;
            pixelShaderResourceDetours = {};
            pixelShaderResourceDetourCount = 0;
            pixelShaderSamplerDetours = {};
            pixelShaderSamplerDetourCount = 0;
            pixelShaderCreationDetour = {};
            pixelShaderBindDetours = {};
            pixelShaderBindDetourCount = 0;
            drawIndexedDetours = {};
            drawIndexedDetourCount = 0;
            drawDetours = {};
            drawDetourCount = 0;
            drawIndexedInstancedDetours = {};
            drawIndexedInstancedDetourCount = 0;
            drawInstancedDetours = {};
            drawInstancedDetourCount = 0;
            deferredContextCovered = false;
        }

        [[nodiscard]] bool rollbackOutputMergerDetour() noexcept
        {
            outputMergerStrictPassThrough.store(
                true,
                std::memory_order_release);
            pixelShaderResourceWitnessEnabled.store(
                false,
                std::memory_order_release);
            bool restored = true;
            bool activeResidentHook{};
            for (std::size_t remaining = drawInstancedDetourCount;
                 remaining > 0;
                 --remaining) {
                auto& detour = drawInstancedDetours[remaining - 1];
                if (!detour.created || !detour.target) {
                    continue;
                }
                const auto disableStatus = MH_DisableHook(detour.target);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    restored = false;
                    activeResidentHook =
                        activeResidentHook || detour.activated;
                    continue;
                }
                detour.activated = false;
                const auto removeStatus = MH_RemoveHook(detour.target);
                if (removeStatus != MH_OK) {
                    restored = false;
                } else {
                    detour.created = false;
                }
            }
            for (std::size_t remaining = drawIndexedInstancedDetourCount;
                 remaining > 0;
                 --remaining) {
                auto& detour = drawIndexedInstancedDetours[remaining - 1];
                if (!detour.created || !detour.target) {
                    continue;
                }
                const auto disableStatus = MH_DisableHook(detour.target);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    restored = false;
                    activeResidentHook =
                        activeResidentHook || detour.activated;
                    continue;
                }
                detour.activated = false;
                const auto removeStatus = MH_RemoveHook(detour.target);
                if (removeStatus != MH_OK) {
                    restored = false;
                } else {
                    detour.created = false;
                }
            }
            for (std::size_t remaining = drawDetourCount;
                 remaining > 0;
                 --remaining) {
                auto& detour = drawDetours[remaining - 1];
                if (!detour.created || !detour.target) {
                    continue;
                }
                const auto disableStatus = MH_DisableHook(detour.target);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    restored = false;
                    activeResidentHook =
                        activeResidentHook || detour.activated;
                    continue;
                }
                detour.activated = false;
                const auto removeStatus = MH_RemoveHook(detour.target);
                if (removeStatus != MH_OK) {
                    restored = false;
                } else {
                    detour.created = false;
                }
            }
            for (std::size_t remaining = drawIndexedDetourCount;
                 remaining > 0;
                 --remaining) {
                auto& detour = drawIndexedDetours[remaining - 1];
                if (!detour.created || !detour.target) {
                    continue;
                }
                const auto disableStatus = MH_DisableHook(detour.target);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    restored = false;
                    activeResidentHook =
                        activeResidentHook || detour.activated;
                    continue;
                }
                detour.activated = false;
                const auto removeStatus = MH_RemoveHook(detour.target);
                if (removeStatus != MH_OK) {
                    restored = false;
                } else {
                    detour.created = false;
                }
            }
            for (std::size_t remaining = pixelShaderBindDetourCount;
                 remaining > 0;
                 --remaining) {
                auto& detour = pixelShaderBindDetours[remaining - 1];
                if (!detour.created || !detour.target) {
                    continue;
                }
                const auto disableStatus = MH_DisableHook(detour.target);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    restored = false;
                    activeResidentHook =
                        activeResidentHook || detour.activated;
                    continue;
                }
                detour.activated = false;
                const auto removeStatus = MH_RemoveHook(detour.target);
                if (removeStatus != MH_OK) {
                    restored = false;
                } else {
                    detour.created = false;
                }
            }
            if (pixelShaderCreationDetour.created &&
                pixelShaderCreationDetour.target) {
                const auto disableStatus = MH_DisableHook(
                    pixelShaderCreationDetour.target);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    restored = false;
                    activeResidentHook = activeResidentHook ||
                        pixelShaderCreationDetour.activated;
                } else {
                    pixelShaderCreationDetour.activated = false;
                    if (MH_RemoveHook(pixelShaderCreationDetour.target) !=
                        MH_OK) {
                        restored = false;
                    } else {
                        pixelShaderCreationDetour.created = false;
                    }
                }
            }
            for (std::size_t remaining = pixelShaderSamplerDetourCount;
                 remaining > 0;
                 --remaining) {
                auto& detour = pixelShaderSamplerDetours[remaining - 1];
                if (!detour.created || !detour.target) {
                    continue;
                }
                const auto disableStatus = MH_DisableHook(detour.target);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    restored = false;
                    activeResidentHook =
                        activeResidentHook || detour.activated;
                    continue;
                }
                detour.activated = false;
                const auto removeStatus = MH_RemoveHook(detour.target);
                if (removeStatus != MH_OK) {
                    restored = false;
                } else {
                    detour.created = false;
                }
            }
            for (std::size_t remaining = pixelShaderResourceDetourCount;
                 remaining > 0;
                 --remaining) {
                auto& detour = pixelShaderResourceDetours[remaining - 1];
                if (!detour.created || !detour.target) {
                    continue;
                }
                const auto disableStatus = MH_DisableHook(detour.target);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    restored = false;
                    activeResidentHook =
                        activeResidentHook || detour.activated;
                    continue;
                }
                detour.activated = false;
                const auto removeStatus = MH_RemoveHook(detour.target);
                if (removeStatus != MH_OK) {
                    restored = false;
                } else {
                    detour.created = false;
                }
            }
            for (std::size_t remaining = outputMergerDetourCount;
                 remaining > 0;
                 --remaining) {
                auto& detour = outputMergerDetours[remaining - 1];
                if (!detour.created || !detour.target) {
                    continue;
                }
                const auto disableStatus = MH_DisableHook(detour.target);
                if (disableStatus != MH_OK &&
                    disableStatus != MH_ERROR_DISABLED) {
                    restored = false;
                    activeResidentHook =
                        activeResidentHook || detour.activated;
                    continue;
                }
                detour.activated = false;
                const auto removeStatus = MH_RemoveHook(detour.target);
                if (removeStatus != MH_OK) {
                    restored = false;
                } else {
                    detour.created = false;
                }
            }
            outputMergerDetourInstalled.store(
                activeResidentHook,
                std::memory_order_release);
            pixelShaderResourceDetourInstalled.store(
                activeResidentHook,
                std::memory_order_release);
            pixelShaderSamplerDetourInstalled.store(
                activeResidentHook,
                std::memory_order_release);
            pixelShaderCreationDetourInstalled.store(
                activeResidentHook,
                std::memory_order_release);
            pixelShaderBindDetourInstalled.store(
                activeResidentHook,
                std::memory_order_release);
            drawIndexedDetourInstalled.store(
                activeResidentHook,
                std::memory_order_release);
            drawDetourInstalled.store(
                activeResidentHook,
                std::memory_order_release);
            drawIndexedInstancedDetourInstalled.store(
                activeResidentHook,
                std::memory_order_release);
            drawInstancedDetourInstalled.store(
                activeResidentHook,
                std::memory_order_release);
            if (!restored) {
                return false;
            }

            const auto uninitializeStatus = !minHookInitialized ||
                MH_Uninitialize() == MH_OK;
            minHookInitialized = !uninitializeStatus;
            clearOutputMergerDetourState();
            return uninitializeStatus;
        }

        void STDMETHODCALLTYPE hookOutputMergerSetRenderTargets(
            ID3D11DeviceContext* context,
            UINT renderTargetCount,
            ID3D11RenderTargetView* const* renderTargetViews,
            ID3D11DepthStencilView* depthStencilView) noexcept;

        void STDMETHODCALLTYPE hookPixelShaderSetResources(
            ID3D11DeviceContext* context,
            UINT startSlot,
            UINT viewCount,
            ID3D11ShaderResourceView* const* views) noexcept;

        void STDMETHODCALLTYPE hookPixelShaderSetSamplers(
            ID3D11DeviceContext* context,
            UINT startSlot,
            UINT samplerCount,
            ID3D11SamplerState* const* samplers) noexcept;

        HRESULT STDMETHODCALLTYPE hookCreatePixelShader(
            ID3D11Device* device,
            const void* bytecode,
            SIZE_T bytecodeLength,
            ID3D11ClassLinkage* classLinkage,
            ID3D11PixelShader** shader) noexcept;

        void STDMETHODCALLTYPE hookPixelShaderSetShader(
            ID3D11DeviceContext* context,
            ID3D11PixelShader* shader,
            ID3D11ClassInstance* const* classInstances,
            UINT classInstanceCount) noexcept;

        void STDMETHODCALLTYPE hookDrawIndexed(
            ID3D11DeviceContext* context,
            UINT indexCount,
            UINT startIndexLocation,
            INT baseVertexLocation) noexcept;

        void STDMETHODCALLTYPE hookDraw(
            ID3D11DeviceContext* context,
            UINT vertexCount,
            UINT startVertexLocation) noexcept;

        void STDMETHODCALLTYPE hookDrawIndexedInstanced(
            ID3D11DeviceContext* context,
            UINT indexCountPerInstance,
            UINT instanceCount,
            UINT startIndexLocation,
            INT baseVertexLocation,
            UINT startInstanceLocation) noexcept;

        void STDMETHODCALLTYPE hookDrawInstanced(
            ID3D11DeviceContext* context,
            UINT vertexCountPerInstance,
            UINT instanceCount,
            UINT startVertexLocation,
            UINT startInstanceLocation) noexcept;

        [[nodiscard]] bool readOutputMergerTarget(
            ID3D11DeviceContext* context,
            void*& target) noexcept
        {
            target = nullptr;
            void** contextVtable{};
            return context &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(context),
                    contextVtable) &&
                contextVtable &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(contextVtable) +
                        outputMergerSetRenderTargetsVtableIndex *
                            sizeof(void*),
                    target) &&
                target;
        }

        template <class Detour, std::size_t Capacity>
        [[nodiscard]] auto originalForContext(
            ID3D11DeviceContext* context,
            const std::array<Detour, Capacity>& detours,
            std::size_t detourCount,
            std::size_t vtableIndex) noexcept -> decltype(Detour::original)
        {
            if (!context) {
                return nullptr;
            }
            auto** vtable = *reinterpret_cast<void***>(context);
            auto* target = vtable[vtableIndex];
            for (std::size_t index = 0; index < detourCount; ++index) {
                if (detours[index].target == target) {
                    return detours[index].original;
                }
            }

            const auto contextType = context->GetType();
            if (contextType != D3D11_DEVICE_CONTEXT_IMMEDIATE &&
                contextType != D3D11_DEVICE_CONTEXT_DEFERRED) {
                return nullptr;
            }
            const auto contextTypeMask = 1u << contextType;
            decltype(Detour::original) matchingOriginal{};
            for (std::size_t index = 0; index < detourCount; ++index) {
                const auto& detour = detours[index];
                if ((detour.contextTypeMask & contextTypeMask) == 0 ||
                    !detour.original) {
                    continue;
                }
                if (matchingOriginal && matchingOriginal != detour.original) {
                    return nullptr;
                }
                matchingOriginal = detour.original;
            }
            if (matchingOriginal) {
                contextTypeDispatchFallbacks.fetch_add(
                    1,
                    std::memory_order_relaxed);
            }
            return matchingOriginal;
        }

        [[nodiscard]] OutputMergerSetRenderTargets
            originalOutputMergerFor(
                ID3D11DeviceContext* context) noexcept
        {
            return originalForContext(
                context,
                outputMergerDetours,
                outputMergerDetourCount,
                outputMergerSetRenderTargetsVtableIndex);
        }

        [[nodiscard]] bool readPixelShaderResourceTarget(
            ID3D11DeviceContext* context,
            void*& target) noexcept
        {
            target = nullptr;
            void** contextVtable{};
            return context &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(context),
                    contextVtable) &&
                contextVtable &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(contextVtable) +
                        pixelShaderSetResourcesVtableIndex * sizeof(void*),
                    target) &&
                target;
        }

        [[nodiscard]] PixelShaderSetResources
            originalPixelShaderResourceFor(
                ID3D11DeviceContext* context) noexcept
        {
            return originalForContext(
                context,
                pixelShaderResourceDetours,
                pixelShaderResourceDetourCount,
                pixelShaderSetResourcesVtableIndex);
        }

        [[nodiscard]] bool readPixelShaderSamplerTarget(
            ID3D11DeviceContext* context,
            void*& target) noexcept
        {
            target = nullptr;
            void** contextVtable{};
            return context &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(context),
                    contextVtable) &&
                contextVtable &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(contextVtable) +
                        pixelShaderSetSamplersVtableIndex * sizeof(void*),
                    target) &&
                target;
        }

        [[nodiscard]] PixelShaderSetSamplers originalPixelShaderSamplerFor(
            ID3D11DeviceContext* context) noexcept
        {
            return originalForContext(
                context,
                pixelShaderSamplerDetours,
                pixelShaderSamplerDetourCount,
                pixelShaderSetSamplersVtableIndex);
        }

        [[nodiscard]] bool readPixelShaderCreationTarget(
            ID3D11Device* device,
            void*& target) noexcept
        {
            target = nullptr;
            void** deviceVtable{};
            return device &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(device),
                    deviceVtable) &&
                deviceVtable &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(deviceVtable) +
                        createPixelShaderVtableIndex * sizeof(void*),
                    target) &&
                target;
        }

        [[nodiscard]] bool readPixelShaderBindTarget(
            ID3D11DeviceContext* context,
            void*& target) noexcept
        {
            target = nullptr;
            void** contextVtable{};
            return context &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(context),
                    contextVtable) &&
                contextVtable &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(contextVtable) +
                        pixelShaderSetShaderVtableIndex * sizeof(void*),
                    target) &&
                target;
        }

        [[nodiscard]] PixelShaderSetShader originalPixelShaderBindFor(
            ID3D11DeviceContext* context) noexcept
        {
            return originalForContext(
                context,
                pixelShaderBindDetours,
                pixelShaderBindDetourCount,
                pixelShaderSetShaderVtableIndex);
        }

        [[nodiscard]] bool readDrawIndexedTarget(
            ID3D11DeviceContext* context,
            void*& target) noexcept
        {
            target = nullptr;
            void** contextVtable{};
            return context &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(context),
                    contextVtable) &&
                contextVtable &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(contextVtable) +
                        drawIndexedVtableIndex * sizeof(void*),
                    target) &&
                target;
        }

        [[nodiscard]] DrawIndexed originalDrawIndexedFor(
            ID3D11DeviceContext* context) noexcept
        {
            return originalForContext(
                context,
                drawIndexedDetours,
                drawIndexedDetourCount,
                drawIndexedVtableIndex);
        }

        [[nodiscard]] bool readDrawTarget(
            ID3D11DeviceContext* context,
            void*& target) noexcept
        {
            target = nullptr;
            void** contextVtable{};
            return context &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(context),
                    contextVtable) &&
                contextVtable &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(contextVtable) +
                        drawVtableIndex * sizeof(void*),
                    target) &&
                target;
        }

        [[nodiscard]] Draw originalDrawFor(
            ID3D11DeviceContext* context) noexcept
        {
            return originalForContext(
                context,
                drawDetours,
                drawDetourCount,
                drawVtableIndex);
        }

        [[nodiscard]] bool readDrawIndexedInstancedTarget(
            ID3D11DeviceContext* context,
            void*& target) noexcept
        {
            target = nullptr;
            void** contextVtable{};
            return context &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(context),
                    contextVtable) &&
                contextVtable &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(contextVtable) +
                        drawIndexedInstancedVtableIndex * sizeof(void*),
                    target) &&
                target;
        }

        [[nodiscard]] DrawIndexedInstanced
            originalDrawIndexedInstancedFor(
                ID3D11DeviceContext* context) noexcept
        {
            return originalForContext(
                context,
                drawIndexedInstancedDetours,
                drawIndexedInstancedDetourCount,
                drawIndexedInstancedVtableIndex);
        }

        [[nodiscard]] bool readDrawInstancedTarget(
            ID3D11DeviceContext* context,
            void*& target) noexcept
        {
            target = nullptr;
            void** contextVtable{};
            return context &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(context),
                    contextVtable) &&
                contextVtable &&
                readProcessValue(
                    reinterpret_cast<std::uintptr_t>(contextVtable) +
                        drawInstancedVtableIndex * sizeof(void*),
                    target) &&
                target;
        }

        [[nodiscard]] DrawInstanced originalDrawInstancedFor(
            ID3D11DeviceContext* context) noexcept
        {
            return originalForContext(
                context,
                drawInstancedDetours,
                drawInstancedDetourCount,
                drawInstancedVtableIndex);
        }

        [[nodiscard]] bool installOutputMergerDetourIfReady() noexcept
        {
            std::scoped_lock lock(lifecycleMutex);
            if (outputMergerDetourInstalled.load(
                    std::memory_order_acquire)) {
                return outputMergerDetourPatchesOwned();
            }
            if (outputMergerInstallAttempted.load(
                    std::memory_order_acquire) ||
                !captureRequested.load(std::memory_order_acquire)) {
                return false;
            }

            auto* immediateContext = capturedD3D11Context();
            auto* device = capturedD3D11Device();
            if (!immediateContext || !device) {
                return false;
            }
            outputMergerInstallAttempted.store(
                true,
                std::memory_order_release);

            ComPtr<ID3D11DeviceContext> deferredContext;
            const auto deferredResult = device->CreateDeferredContext(
                0,
                deferredContext.GetAddressOf());
            if (FAILED(deferredResult) || !deferredContext) {
                logging::critical(
                    "D3D11 deferred-context creation failed during output-merger coverage discovery: result=0x{:08X}; depth census remains disabled.",
                    static_cast<std::uint32_t>(deferredResult));
                clearOutputMergerDetourState();
                return false;
            }

            const auto d3d11 = GetModuleHandleW(L"d3d11.dll");
            void* pixelShaderCreationTarget{};
            if (!readPixelShaderCreationTarget(
                    device,
                    pixelShaderCreationTarget) ||
                !isExecutableAddress(pixelShaderCreationTarget) ||
                !addressBelongsToModule(
                    pixelShaderCreationTarget,
                    d3d11)) {
                logging::critical(
                    "D3D11 CreatePixelShader identity gate rejected target={}; exact DFLight shader identity remains unavailable.",
                    pixelShaderCreationTarget);
                clearOutputMergerDetourState();
                return false;
            }
            pixelShaderCreationDetour.target = pixelShaderCreationTarget;
            const std::array<ID3D11DeviceContext*, 2> contexts{
                immediateContext,
                deferredContext.Get()
            };
            constexpr std::array<std::uint32_t, 2> contextTypeMasks{
                1u << D3D11_DEVICE_CONTEXT_IMMEDIATE,
                1u << D3D11_DEVICE_CONTEXT_DEFERRED
            };
            for (std::size_t contextIndex = 0;
                 contextIndex < contexts.size();
                 ++contextIndex) {
                void* target{};
                if (!readOutputMergerTarget(contexts[contextIndex], target) ||
                    !isExecutableAddress(target) ||
                    !addressBelongsToModule(target, d3d11)) {
                    logging::critical(
                        "D3D11 output-merger method identity gate rejected contextType={} target={}; depth census remains disabled.",
                        contextIndex,
                        target);
                    clearOutputMergerDetourState();
                    return false;
                }

                bool merged{};
                for (std::size_t index = 0;
                     index < outputMergerDetourCount;
                     ++index) {
                    if (outputMergerDetours[index].target == target) {
                        outputMergerDetours[index].contextTypeMask |=
                            contextTypeMasks[contextIndex];
                        merged = true;
                        break;
                    }
                }
                if (!merged) {
                    if (outputMergerDetourCount >=
                        outputMergerDetours.size()) {
                        logging::critical(
                            "D3D11 output-merger implementation count exceeded fixed capacity {}.",
                            outputMergerDetours.size());
                        clearOutputMergerDetourState();
                        return false;
                    }
                    auto& detour = outputMergerDetours[
                        outputMergerDetourCount++];
                    detour.target = target;
                    detour.contextTypeMask =
                        contextTypeMasks[contextIndex];
                }

                void* pixelShaderResourceTarget{};
                if (!readPixelShaderResourceTarget(
                        contexts[contextIndex],
                        pixelShaderResourceTarget) ||
                    !isExecutableAddress(pixelShaderResourceTarget) ||
                    !addressBelongsToModule(
                        pixelShaderResourceTarget,
                        d3d11)) {
                    logging::critical(
                        "D3D11 pixel-resource method identity gate rejected contextType={} target={}; GPU DFLight binding witness remains disabled.",
                        contextIndex,
                        pixelShaderResourceTarget);
                    clearOutputMergerDetourState();
                    return false;
                }

                bool pixelShaderResourceMerged{};
                for (std::size_t index = 0;
                     index < pixelShaderResourceDetourCount;
                     ++index) {
                    if (pixelShaderResourceDetours[index].target ==
                        pixelShaderResourceTarget) {
                        pixelShaderResourceDetours[index].contextTypeMask |=
                            contextTypeMasks[contextIndex];
                        pixelShaderResourceMerged = true;
                        break;
                    }
                }
                if (!pixelShaderResourceMerged) {
                    if (pixelShaderResourceDetourCount >=
                        pixelShaderResourceDetours.size()) {
                        logging::critical(
                            "D3D11 pixel-resource implementation count exceeded fixed capacity {}.",
                            pixelShaderResourceDetours.size());
                        clearOutputMergerDetourState();
                        return false;
                    }
                    auto& detour = pixelShaderResourceDetours[
                        pixelShaderResourceDetourCount++];
                    detour.target = pixelShaderResourceTarget;
                    detour.contextTypeMask =
                        contextTypeMasks[contextIndex];
                }

                void* pixelShaderSamplerTarget{};
                if (!readPixelShaderSamplerTarget(
                        contexts[contextIndex],
                        pixelShaderSamplerTarget) ||
                    !isExecutableAddress(pixelShaderSamplerTarget) ||
                    !addressBelongsToModule(
                        pixelShaderSamplerTarget,
                        d3d11)) {
                    logging::critical(
                        "D3D11 pixel-sampler method identity gate rejected contextType={} target={}; GPU DFLight binding witness remains disabled.",
                        contextIndex,
                        pixelShaderSamplerTarget);
                    clearOutputMergerDetourState();
                    return false;
                }

                bool pixelShaderSamplerMerged{};
                for (std::size_t index = 0;
                     index < pixelShaderSamplerDetourCount;
                     ++index) {
                    if (pixelShaderSamplerDetours[index].target ==
                        pixelShaderSamplerTarget) {
                        pixelShaderSamplerDetours[index].contextTypeMask |=
                            contextTypeMasks[contextIndex];
                        pixelShaderSamplerMerged = true;
                        break;
                    }
                }
                if (!pixelShaderSamplerMerged) {
                    if (pixelShaderSamplerDetourCount >=
                        pixelShaderSamplerDetours.size()) {
                        logging::critical(
                            "D3D11 pixel-sampler implementation count exceeded fixed capacity {}.",
                            pixelShaderSamplerDetours.size());
                        clearOutputMergerDetourState();
                        return false;
                    }
                    auto& detour = pixelShaderSamplerDetours[
                        pixelShaderSamplerDetourCount++];
                    detour.target = pixelShaderSamplerTarget;
                    detour.contextTypeMask =
                        contextTypeMasks[contextIndex];
                }

                void* pixelShaderBindTarget{};
                if (!readPixelShaderBindTarget(
                        contexts[contextIndex],
                        pixelShaderBindTarget) ||
                    !isExecutableAddress(pixelShaderBindTarget) ||
                    !addressBelongsToModule(
                        pixelShaderBindTarget,
                        d3d11)) {
                    logging::critical(
                        "D3D11 PSSetShader identity gate rejected contextType={} target={}; exact DFLight shader ownership remains unavailable.",
                        contextIndex,
                        pixelShaderBindTarget);
                    clearOutputMergerDetourState();
                    return false;
                }

                bool pixelShaderBindMerged{};
                for (std::size_t index = 0;
                     index < pixelShaderBindDetourCount;
                     ++index) {
                    if (pixelShaderBindDetours[index].target ==
                        pixelShaderBindTarget) {
                        pixelShaderBindDetours[index].contextTypeMask |=
                            contextTypeMasks[contextIndex];
                        pixelShaderBindMerged = true;
                        break;
                    }
                }
                if (!pixelShaderBindMerged) {
                    if (pixelShaderBindDetourCount >=
                        pixelShaderBindDetours.size()) {
                        logging::critical(
                            "D3D11 PSSetShader implementation count exceeded fixed capacity {}.",
                            pixelShaderBindDetours.size());
                        clearOutputMergerDetourState();
                        return false;
                    }
                    auto& detour = pixelShaderBindDetours[
                        pixelShaderBindDetourCount++];
                    detour.target = pixelShaderBindTarget;
                    detour.contextTypeMask =
                        contextTypeMasks[contextIndex];
                }

                void* drawIndexedTarget{};
                if (!readDrawIndexedTarget(
                        contexts[contextIndex],
                        drawIndexedTarget) ||
                    !isExecutableAddress(drawIndexedTarget) ||
                    !addressBelongsToModule(drawIndexedTarget, d3d11)) {
                    logging::critical(
                        "D3D11 DrawIndexed identity gate rejected contextType={} target={}; post-draw DFLight witness remains disabled.",
                        contextIndex,
                        drawIndexedTarget);
                    clearOutputMergerDetourState();
                    return false;
                }

                bool drawIndexedMerged{};
                for (std::size_t index = 0;
                     index < drawIndexedDetourCount;
                     ++index) {
                    if (drawIndexedDetours[index].target ==
                        drawIndexedTarget) {
                        drawIndexedDetours[index].contextTypeMask |=
                            contextTypeMasks[contextIndex];
                        drawIndexedMerged = true;
                        break;
                    }
                }
                if (!drawIndexedMerged) {
                    if (drawIndexedDetourCount >=
                        drawIndexedDetours.size()) {
                        logging::critical(
                            "D3D11 DrawIndexed implementation count exceeded fixed capacity {}.",
                            drawIndexedDetours.size());
                        clearOutputMergerDetourState();
                        return false;
                    }
                    auto& detour = drawIndexedDetours[
                        drawIndexedDetourCount++];
                    detour.target = drawIndexedTarget;
                    detour.contextTypeMask =
                        contextTypeMasks[contextIndex];
                }

                void* drawTarget{};
                if (!readDrawTarget(contexts[contextIndex], drawTarget) ||
                    !isExecutableAddress(drawTarget) ||
                    !addressBelongsToModule(drawTarget, d3d11)) {
                    logging::critical(
                        "D3D11 Draw identity gate rejected contextType={} target={}; post-draw DFLight witness remains disabled.",
                        contextIndex,
                        drawTarget);
                    clearOutputMergerDetourState();
                    return false;
                }

                bool drawMerged{};
                for (std::size_t index = 0;
                     index < drawDetourCount;
                     ++index) {
                    if (drawDetours[index].target == drawTarget) {
                        drawDetours[index].contextTypeMask |=
                            contextTypeMasks[contextIndex];
                        drawMerged = true;
                        break;
                    }
                }
                if (!drawMerged) {
                    if (drawDetourCount >= drawDetours.size()) {
                        logging::critical(
                            "D3D11 Draw implementation count exceeded fixed capacity {}.",
                            drawDetours.size());
                        clearOutputMergerDetourState();
                        return false;
                    }
                    auto& detour = drawDetours[drawDetourCount++];
                    detour.target = drawTarget;
                    detour.contextTypeMask =
                        contextTypeMasks[contextIndex];
                }

                void* drawIndexedInstancedTarget{};
                if (!readDrawIndexedInstancedTarget(
                        contexts[contextIndex],
                        drawIndexedInstancedTarget) ||
                    !isExecutableAddress(drawIndexedInstancedTarget) ||
                    !addressBelongsToModule(
                        drawIndexedInstancedTarget,
                        d3d11)) {
                    logging::critical(
                        "D3D11 DrawIndexedInstanced identity gate rejected contextType={} target={}; post-draw DFLight witness remains disabled.",
                        contextIndex,
                        drawIndexedInstancedTarget);
                    clearOutputMergerDetourState();
                    return false;
                }

                bool drawIndexedInstancedMerged{};
                for (std::size_t index = 0;
                     index < drawIndexedInstancedDetourCount;
                     ++index) {
                    if (drawIndexedInstancedDetours[index].target ==
                        drawIndexedInstancedTarget) {
                        drawIndexedInstancedDetours[index].contextTypeMask |=
                            contextTypeMasks[contextIndex];
                        drawIndexedInstancedMerged = true;
                        break;
                    }
                }
                if (!drawIndexedInstancedMerged) {
                    if (drawIndexedInstancedDetourCount >=
                        drawIndexedInstancedDetours.size()) {
                        logging::critical(
                            "D3D11 DrawIndexedInstanced implementation count exceeded fixed capacity {}.",
                            drawIndexedInstancedDetours.size());
                        clearOutputMergerDetourState();
                        return false;
                    }
                    auto& detour = drawIndexedInstancedDetours[
                        drawIndexedInstancedDetourCount++];
                    detour.target = drawIndexedInstancedTarget;
                    detour.contextTypeMask =
                        contextTypeMasks[contextIndex];
                }

                void* drawInstancedTarget{};
                if (!readDrawInstancedTarget(
                        contexts[contextIndex],
                        drawInstancedTarget) ||
                    !isExecutableAddress(drawInstancedTarget) ||
                    !addressBelongsToModule(drawInstancedTarget, d3d11)) {
                    logging::critical(
                        "D3D11 DrawInstanced identity gate rejected contextType={} target={}; post-draw DFLight witness remains disabled.",
                        contextIndex,
                        drawInstancedTarget);
                    clearOutputMergerDetourState();
                    return false;
                }

                bool drawInstancedMerged{};
                for (std::size_t index = 0;
                     index < drawInstancedDetourCount;
                     ++index) {
                    if (drawInstancedDetours[index].target ==
                        drawInstancedTarget) {
                        drawInstancedDetours[index].contextTypeMask |=
                            contextTypeMasks[contextIndex];
                        drawInstancedMerged = true;
                        break;
                    }
                }
                if (!drawInstancedMerged) {
                    if (drawInstancedDetourCount >=
                        drawInstancedDetours.size()) {
                        logging::critical(
                            "D3D11 DrawInstanced implementation count exceeded fixed capacity {}.",
                            drawInstancedDetours.size());
                        clearOutputMergerDetourState();
                        return false;
                    }
                    auto& detour = drawInstancedDetours[
                        drawInstancedDetourCount++];
                    detour.target = drawInstancedTarget;
                    detour.contextTypeMask =
                        contextTypeMasks[contextIndex];
                }
            }
            deferredContextCovered = true;

            auto status = MH_Initialize();
            if (status != MH_OK) {
                logging::critical(
                    "MinHook initialization for bounded output-merger census failed: {} ({}).",
                    minHookStatusName(status),
                    static_cast<int>(status));
                clearOutputMergerDetourState();
                return false;
            }
            minHookInitialized = true;

            void* createPixelShaderTrampoline{};
            status = MH_CreateHook(
                pixelShaderCreationDetour.target,
                reinterpret_cast<void*>(&hookCreatePixelShader),
                &createPixelShaderTrampoline);
            if (status != MH_OK ||
                !isExecutableAddress(createPixelShaderTrampoline)) {
                logging::critical(
                    "D3D11 CreatePixelShader detour creation/prologue validation failed: {} ({}), trampoline={}.",
                    minHookStatusName(status),
                    static_cast<int>(status),
                    createPixelShaderTrampoline);
                const auto restored = rollbackOutputMergerDetour();
                if (!restored) {
                    logging::critical(
                        "CreatePixelShader detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                }
                return false;
            }
            pixelShaderCreationDetour.created = true;
            pixelShaderCreationDetour.original =
                reinterpret_cast<CreatePixelShader>(
                    createPixelShaderTrampoline);

            for (std::size_t index = 0;
                 index < pixelShaderBindDetourCount;
                 ++index) {
                auto& detour = pixelShaderBindDetours[index];
                void* trampoline{};
                status = MH_CreateHook(
                    detour.target,
                    reinterpret_cast<void*>(&hookPixelShaderSetShader),
                    &trampoline);
                if (status != MH_OK || !isExecutableAddress(trampoline)) {
                    logging::critical(
                        "D3D11 PSSetShader detour {} creation/prologue validation failed: {} ({}), trampoline={}.",
                        index,
                        minHookStatusName(status),
                        static_cast<int>(status),
                        trampoline);
                    const auto restored = rollbackOutputMergerDetour();
                    if (!restored) {
                        logging::critical(
                            "PSSetShader detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                    }
                    return false;
                }
                detour.created = true;
                detour.original =
                    reinterpret_cast<PixelShaderSetShader>(trampoline);
            }

            for (std::size_t index = 0;
                 index < outputMergerDetourCount;
                 ++index) {
                auto& detour = outputMergerDetours[index];
                void* trampoline{};
                status = MH_CreateHook(
                    detour.target,
                    reinterpret_cast<void*>(
                        &hookOutputMergerSetRenderTargets),
                    &trampoline);
                if (status != MH_OK || !isExecutableAddress(trampoline)) {
                    logging::critical(
                        "D3D11 output-merger detour {} creation/prologue validation failed: {} ({}), trampoline={}.",
                        index,
                        minHookStatusName(status),
                        static_cast<int>(status),
                        trampoline);
                    const auto restored = rollbackOutputMergerDetour();
                    if (!restored) {
                        logging::critical(
                            "Output-merger detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                    }
                    return false;
                }
                detour.created = true;
                detour.original =
                    reinterpret_cast<OutputMergerSetRenderTargets>(
                        trampoline);
            }

            for (std::size_t index = 0;
                 index < pixelShaderResourceDetourCount;
                 ++index) {
                auto& detour = pixelShaderResourceDetours[index];
                void* trampoline{};
                status = MH_CreateHook(
                    detour.target,
                    reinterpret_cast<void*>(&hookPixelShaderSetResources),
                    &trampoline);
                if (status != MH_OK || !isExecutableAddress(trampoline)) {
                    logging::critical(
                        "D3D11 pixel-resource detour {} creation/prologue validation failed: {} ({}), trampoline={}.",
                        index,
                        minHookStatusName(status),
                        static_cast<int>(status),
                        trampoline);
                    const auto restored = rollbackOutputMergerDetour();
                    if (!restored) {
                        logging::critical(
                            "Pixel-resource detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                    }
                    return false;
                }
                detour.created = true;
                detour.original =
                    reinterpret_cast<PixelShaderSetResources>(trampoline);
            }

            for (std::size_t index = 0;
                 index < pixelShaderSamplerDetourCount;
                 ++index) {
                auto& detour = pixelShaderSamplerDetours[index];
                void* trampoline{};
                status = MH_CreateHook(
                    detour.target,
                    reinterpret_cast<void*>(&hookPixelShaderSetSamplers),
                    &trampoline);
                if (status != MH_OK || !isExecutableAddress(trampoline)) {
                    logging::critical(
                        "D3D11 pixel-sampler detour {} creation/prologue validation failed: {} ({}), trampoline={}.",
                        index,
                        minHookStatusName(status),
                        static_cast<int>(status),
                        trampoline);
                    const auto restored = rollbackOutputMergerDetour();
                    if (!restored) {
                        logging::critical(
                            "Pixel-sampler detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                    }
                    return false;
                }
                detour.created = true;
                detour.original =
                    reinterpret_cast<PixelShaderSetSamplers>(trampoline);
            }

            for (std::size_t index = 0;
                 index < drawIndexedDetourCount;
                 ++index) {
                auto& detour = drawIndexedDetours[index];
                void* trampoline{};
                status = MH_CreateHook(
                    detour.target,
                    reinterpret_cast<void*>(&hookDrawIndexed),
                    &trampoline);
                if (status != MH_OK || !isExecutableAddress(trampoline)) {
                    logging::critical(
                        "D3D11 DrawIndexed detour {} creation/prologue validation failed: {} ({}), trampoline={}.",
                        index,
                        minHookStatusName(status),
                        static_cast<int>(status),
                        trampoline);
                    const auto restored = rollbackOutputMergerDetour();
                    if (!restored) {
                        logging::critical(
                            "DrawIndexed detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                    }
                    return false;
                }
                detour.created = true;
                detour.original = reinterpret_cast<DrawIndexed>(trampoline);
            }

            for (std::size_t index = 0;
                 index < drawDetourCount;
                 ++index) {
                auto& detour = drawDetours[index];
                void* trampoline{};
                status = MH_CreateHook(
                    detour.target,
                    reinterpret_cast<void*>(&hookDraw),
                    &trampoline);
                if (status != MH_OK || !isExecutableAddress(trampoline)) {
                    logging::critical(
                        "D3D11 Draw detour {} creation/prologue validation failed: {} ({}), trampoline={}.",
                        index,
                        minHookStatusName(status),
                        static_cast<int>(status),
                        trampoline);
                    const auto restored = rollbackOutputMergerDetour();
                    if (!restored) {
                        logging::critical(
                            "Draw detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                    }
                    return false;
                }
                detour.created = true;
                detour.original = reinterpret_cast<Draw>(trampoline);
            }

            for (std::size_t index = 0;
                 index < drawIndexedInstancedDetourCount;
                 ++index) {
                auto& detour = drawIndexedInstancedDetours[index];
                void* trampoline{};
                status = MH_CreateHook(
                    detour.target,
                    reinterpret_cast<void*>(&hookDrawIndexedInstanced),
                    &trampoline);
                if (status != MH_OK || !isExecutableAddress(trampoline)) {
                    logging::critical(
                        "D3D11 DrawIndexedInstanced detour {} creation/prologue validation failed: {} ({}), trampoline={}.",
                        index,
                        minHookStatusName(status),
                        static_cast<int>(status),
                        trampoline);
                    const auto restored = rollbackOutputMergerDetour();
                    if (!restored) {
                        logging::critical(
                            "DrawIndexedInstanced detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                    }
                    return false;
                }
                detour.created = true;
                detour.original =
                    reinterpret_cast<DrawIndexedInstanced>(trampoline);
            }

            for (std::size_t index = 0;
                 index < drawInstancedDetourCount;
                 ++index) {
                auto& detour = drawInstancedDetours[index];
                void* trampoline{};
                status = MH_CreateHook(
                    detour.target,
                    reinterpret_cast<void*>(&hookDrawInstanced),
                    &trampoline);
                if (status != MH_OK || !isExecutableAddress(trampoline)) {
                    logging::critical(
                        "D3D11 DrawInstanced detour {} creation/prologue validation failed: {} ({}), trampoline={}.",
                        index,
                        minHookStatusName(status),
                        static_cast<int>(status),
                        trampoline);
                    const auto restored = rollbackOutputMergerDetour();
                    if (!restored) {
                        logging::critical(
                            "DrawInstanced detour creation failure could not be fully rolled back; any resident hook is strict pass-through.");
                    }
                    return false;
                }
                detour.created = true;
                detour.original = reinterpret_cast<DrawInstanced>(trampoline);
            }

            status = MH_QueueEnableHook(
                pixelShaderCreationDetour.target);
            for (std::size_t index = 0;
                 index < pixelShaderBindDetourCount && status == MH_OK;
                 ++index) {
                status = MH_QueueEnableHook(
                    pixelShaderBindDetours[index].target);
            }
            for (std::size_t index = 0;
                 index < outputMergerDetourCount && status == MH_OK;
                 ++index) {
                status = MH_QueueEnableHook(
                    outputMergerDetours[index].target);
            }
            for (std::size_t index = 0;
                 index < pixelShaderResourceDetourCount && status == MH_OK;
                 ++index) {
                status = MH_QueueEnableHook(
                    pixelShaderResourceDetours[index].target);
            }
            for (std::size_t index = 0;
                 index < pixelShaderSamplerDetourCount && status == MH_OK;
                 ++index) {
                status = MH_QueueEnableHook(
                    pixelShaderSamplerDetours[index].target);
            }
            for (std::size_t index = 0;
                 index < drawIndexedDetourCount && status == MH_OK;
                 ++index) {
                status = MH_QueueEnableHook(
                    drawIndexedDetours[index].target);
            }
            for (std::size_t index = 0;
                 index < drawDetourCount && status == MH_OK;
                 ++index) {
                status = MH_QueueEnableHook(drawDetours[index].target);
            }
            for (std::size_t index = 0;
                 index < drawIndexedInstancedDetourCount && status == MH_OK;
                 ++index) {
                status = MH_QueueEnableHook(
                    drawIndexedInstancedDetours[index].target);
            }
            for (std::size_t index = 0;
                 index < drawInstancedDetourCount && status == MH_OK;
                 ++index) {
                status = MH_QueueEnableHook(
                    drawInstancedDetours[index].target);
            }
            if (status == MH_OK) {
                status = MH_ApplyQueued();
            }
            const auto outputMergerActivated = status == MH_OK;
            if (outputMergerActivated) {
                pixelShaderCreationDetour.activated = true;
                for (std::size_t index = 0;
                     index < pixelShaderBindDetourCount;
                     ++index) {
                    pixelShaderBindDetours[index].activated = true;
                }
                for (std::size_t index = 0;
                     index < outputMergerDetourCount;
                     ++index) {
                    outputMergerDetours[index].activated = true;
                }
                for (std::size_t index = 0;
                     index < pixelShaderResourceDetourCount;
                     ++index) {
                    pixelShaderResourceDetours[index].activated = true;
                }
                for (std::size_t index = 0;
                     index < pixelShaderSamplerDetourCount;
                     ++index) {
                    pixelShaderSamplerDetours[index].activated = true;
                }
                for (std::size_t index = 0;
                     index < drawIndexedDetourCount;
                     ++index) {
                    drawIndexedDetours[index].activated = true;
                }
                for (std::size_t index = 0;
                     index < drawDetourCount;
                     ++index) {
                    drawDetours[index].activated = true;
                }
                for (std::size_t index = 0;
                     index < drawIndexedInstancedDetourCount;
                     ++index) {
                    drawIndexedInstancedDetours[index].activated = true;
                }
                for (std::size_t index = 0;
                     index < drawInstancedDetourCount;
                     ++index) {
                    drawInstancedDetours[index].activated = true;
                }
            }
            outputMergerDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            pixelShaderResourceDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            pixelShaderSamplerDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            pixelShaderCreationDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            pixelShaderBindDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            drawIndexedDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            drawDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            drawIndexedInstancedDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            drawInstancedDetourInstalled.store(
                outputMergerActivated,
                std::memory_order_release);
            bool identitiesCaptured = outputMergerActivated;
            if (identitiesCaptured) {
                identitiesCaptured = captureMinHookPatchIdentity(
                    pixelShaderCreationDetour.target,
                    pixelShaderCreationDetour.patch);
            }
            for (std::size_t index = 0;
                 index < pixelShaderBindDetourCount && identitiesCaptured;
                 ++index) {
                identitiesCaptured = captureMinHookPatchIdentity(
                    pixelShaderBindDetours[index].target,
                    pixelShaderBindDetours[index].patch);
            }
            for (std::size_t index = 0;
                 index < outputMergerDetourCount && identitiesCaptured;
                 ++index) {
                identitiesCaptured = captureMinHookPatchIdentity(
                    outputMergerDetours[index].target,
                    outputMergerDetours[index].patch);
            }
            for (std::size_t index = 0;
                 index < pixelShaderResourceDetourCount && identitiesCaptured;
                 ++index) {
                identitiesCaptured = captureMinHookPatchIdentity(
                    pixelShaderResourceDetours[index].target,
                    pixelShaderResourceDetours[index].patch);
            }
            for (std::size_t index = 0;
                 index < pixelShaderSamplerDetourCount && identitiesCaptured;
                 ++index) {
                identitiesCaptured = captureMinHookPatchIdentity(
                    pixelShaderSamplerDetours[index].target,
                    pixelShaderSamplerDetours[index].patch);
            }
            for (std::size_t index = 0;
                 index < drawIndexedDetourCount && identitiesCaptured;
                 ++index) {
                identitiesCaptured = captureMinHookPatchIdentity(
                    drawIndexedDetours[index].target,
                    drawIndexedDetours[index].patch);
            }
            for (std::size_t index = 0;
                 index < drawDetourCount && identitiesCaptured;
                 ++index) {
                identitiesCaptured = captureMinHookPatchIdentity(
                    drawDetours[index].target,
                    drawDetours[index].patch);
            }
            for (std::size_t index = 0;
                 index < drawIndexedInstancedDetourCount &&
                     identitiesCaptured;
                 ++index) {
                identitiesCaptured = captureMinHookPatchIdentity(
                    drawIndexedInstancedDetours[index].target,
                    drawIndexedInstancedDetours[index].patch);
            }
            for (std::size_t index = 0;
                 index < drawInstancedDetourCount && identitiesCaptured;
                 ++index) {
                identitiesCaptured = captureMinHookPatchIdentity(
                    drawInstancedDetours[index].target,
                    drawInstancedDetours[index].patch);
            }
            if (!outputMergerActivated || !identitiesCaptured) {
                logging::critical(
                    "D3D11 output-merger detour activation/ownership validation failed: {} ({}).",
                    minHookStatusName(status),
                    static_cast<int>(status));
                const auto restored = rollbackOutputMergerDetour();
                if (!restored) {
                    logging::critical(
                        "Output-merger detour activation failure could not be rolled back; resident hook is strict pass-through.");
                }
                return false;
            }

            outputMergerStrictPassThrough.store(
                false,
                std::memory_order_release);
            pixelShaderResourceWitnessEnabled.store(
                true,
                std::memory_order_release);
            captureWindowCount.store(1, std::memory_order_release);
            logging::info(
                "Installed validated early D3D11 output-merger census and exact pixel shader/resource/sampler/draw witnesses across immediate/deferred contexts: vtableIndices=[CreatePS={},PSSetShader={},OM={},PSResources={},PSSamplers={},DrawIndexed={},Draw={}], implementations=[PSSetShader={},OM={},PSResources={},PSSamplers={},DrawIndexed={},Draw={}], CreatePS=[target={},patch={}], PSSetShaderTargets=[{},{}], PSSetShaderPatches=[{},{}], OMTargets=[{},{}], PSResourceTargets=[{},{}], PSSamplerTargets=[{},{}], DrawIndexedTargets=[{},{}], DrawTargets=[{},{}], OMPatches=[{},{}], PSResourcePatches=[{},{}], PSSamplerPatches=[{},{}], DrawIndexedPatches=[{},{}], DrawPatches=[{},{}]; complete native COM vtables remain untouched.",
                createPixelShaderVtableIndex,
                pixelShaderSetShaderVtableIndex,
                outputMergerSetRenderTargetsVtableIndex,
                pixelShaderSetResourcesVtableIndex,
                pixelShaderSetSamplersVtableIndex,
                drawIndexedVtableIndex,
                drawVtableIndex,
                pixelShaderBindDetourCount,
                outputMergerDetourCount,
                pixelShaderResourceDetourCount,
                pixelShaderSamplerDetourCount,
                drawIndexedDetourCount,
                drawDetourCount,
                pixelShaderCreationDetour.target,
                pixelShaderCreationDetour.patch.patchAddress,
                pixelShaderBindDetours[0].target,
                pixelShaderBindDetours[1].target,
                pixelShaderBindDetours[0].patch.patchAddress,
                pixelShaderBindDetours[1].patch.patchAddress,
                outputMergerDetours[0].target,
                outputMergerDetours[1].target,
                pixelShaderResourceDetours[0].target,
                pixelShaderResourceDetours[1].target,
                pixelShaderSamplerDetours[0].target,
                pixelShaderSamplerDetours[1].target,
                drawIndexedDetours[0].target,
                drawIndexedDetours[1].target,
                drawDetours[0].target,
                drawDetours[1].target,
                outputMergerDetours[0].patch.patchAddress,
                outputMergerDetours[1].patch.patchAddress,
                pixelShaderResourceDetours[0].patch.patchAddress,
                pixelShaderResourceDetours[1].patch.patchAddress,
                pixelShaderSamplerDetours[0].patch.patchAddress,
                pixelShaderSamplerDetours[1].patch.patchAddress,
                drawIndexedDetours[0].patch.patchAddress,
                drawIndexedDetours[1].patch.patchAddress,
                drawDetours[0].patch.patchAddress,
                drawDetours[1].patch.patchAddress);
            logging::info(
                "Installed validated D3D11 instanced draw witnesses: vtableIndices=[DrawIndexedInstanced={},DrawInstanced={}], implementations=[{},{}], targets=[{},{},{},{}], patches=[{},{},{},{}].",
                drawIndexedInstancedVtableIndex,
                drawInstancedVtableIndex,
                drawIndexedInstancedDetourCount,
                drawInstancedDetourCount,
                drawIndexedInstancedDetours[0].target,
                drawIndexedInstancedDetours[1].target,
                drawInstancedDetours[0].target,
                drawInstancedDetours[1].target,
                drawIndexedInstancedDetours[0].patch.patchAddress,
                drawIndexedInstancedDetours[1].patch.patchAddress,
                drawInstancedDetours[0].patch.patchAddress,
                drawInstancedDetours[1].patch.patchAddress);
            return true;
        }

        void recordGroupObservation(
            std::uint32_t sourceIndex,
            const GroupObservation& group) noexcept
        {
            std::scoped_lock lock(captureMutex);
            lastSourceIndex = sourceIndex;
            lastGroupObservation = group;
        }

        void finishCaptureBudgetIfNeeded(std::uint64_t attempt) noexcept
        {
            if (attempt <= maximumCaptureAttempts) {
                return;
            }
            if (captureRequested.exchange(false, std::memory_order_acq_rel)) {
                timedOut.store(true, std::memory_order_release);
                outputMergerStrictPassThrough.store(
                    true,
                    std::memory_order_release);
                std::size_t uniqueResources{};
                {
                    std::scoped_lock lock(captureMutex);
                    uniqueResources = retainedResourceCount;
                }
                logging::info(
                    "Output-merger depth census completed its bounded {}-bind window: validDepthBinds={}, scopedDepthBinds={}, unique={}, shaderReadableObserved={}.",
                    maximumCaptureAttempts,
                    successfulCaptures.load(std::memory_order_relaxed),
                    scopedCaptures.load(std::memory_order_relaxed),
                    uniqueResources,
                    qualified.load(std::memory_order_acquire));
            }
        }

        void captureDepthBinding(
            ID3D11DeviceContext* context,
            UINT renderTargetCount,
            ID3D11DepthStencilView* depthView) noexcept
        {
            const auto* scope = activeDirectionalShadowScope;
            if (!context || !depthView) {
                return;
            }
            if (trackKnownDirectionalShadowDepthView(depthView)) {
                return;
            }
            if (outputMergerStrictPassThrough.load(
                    std::memory_order_acquire) ||
                !captureRequested.load(std::memory_order_acquire)) {
                return;
            }

            ComPtr<ID3D11Device> bindingDevice;
            context->GetDevice(bindingDevice.GetAddressOf());
            auto* device = capturedD3D11Device();
            if (!device || bindingDevice.Get() != device) {
                return;
            }

            const auto attempt = captureAttempts.fetch_add(
                1,
                std::memory_order_relaxed) + 1;
            if (attempt > maximumCaptureAttempts) {
                finishCaptureBudgetIfNeeded(attempt);
                return;
            }

            const auto* group = scope ? scope->group : nullptr;
            const auto sourceIndex = scope ? scope->sourceIndex : 0u;
            const auto sourceBit = scope &&
                    sourceIndex < directionalShadowCallsiteCount ?
                1u << sourceIndex : 0u;
            const auto captureClassMask = scope ? 0x1u : 0x2u;
            const auto contextType = context->GetType();
            const auto contextTypeMask =
                contextType == D3D11_DEVICE_CONTEXT_IMMEDIATE ||
                    contextType == D3D11_DEVICE_CONTEXT_DEFERRED ?
                1u << contextType : 0u;

            ComPtr<ID3D11Resource> depthResource;
            depthView->GetResource(depthResource.GetAddressOf());
            ComPtr<ID3D11Texture2D> depthTexture;
            if (!depthResource || FAILED(depthResource.As(&depthTexture)) ||
                !depthTexture) {
                return;
            }
            auto depthIdentity = identity(depthTexture.Get());
            if (!depthIdentity) {
                return;
            }

            D3D11_TEXTURE2D_DESC textureDescription{};
            D3D11_DEPTH_STENCIL_VIEW_DESC viewDescription{};
            depthTexture->GetDesc(&textureDescription);
            depthView->GetDesc(&viewDescription);
            std::uint32_t width{};
            std::uint32_t height{};
            if (!depthExtent(
                    textureDescription,
                    viewDescription,
                    width,
                    height)) {
                return;
            }

            std::uint32_t firstArraySlice{};
            std::uint32_t viewArraySize{ 1 };
            if (viewDescription.ViewDimension ==
                D3D11_DSV_DIMENSION_TEXTURE2DARRAY) {
                firstArraySlice =
                    viewDescription.Texture2DArray.FirstArraySlice;
                viewArraySize = viewDescription.Texture2DArray.ArraySize;
            } else if (viewDescription.ViewDimension ==
                D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY) {
                firstArraySlice =
                    viewDescription.Texture2DMSArray.FirstArraySlice;
                viewArraySize = viewDescription.Texture2DMSArray.ArraySize;
            }
            const auto sliceMask = observedArraySliceMask(
                textureDescription,
                viewDescription);
            const auto producerSequence = latestProducerSequence.load(
                std::memory_order_acquire);

            successfulCaptures.fetch_add(1, std::memory_order_relaxed);
            if (scope) {
                scopedCaptures.fetch_add(1, std::memory_order_relaxed);
            }
            const auto mergeObservation =
                [&](RetainedResource& retained,
                    std::size_t resourceIndex) noexcept {
                    const auto firstScopedCorrelation = scope &&
                        (retained.observation.captureClassMask & 0x1u) == 0;
                    const auto previousSliceMask =
                        retained.observation.observedArraySliceMask;
                    retained.observation.captureClassMask |=
                        captureClassMask;
                    retained.observation.contextTypeMask |=
                        contextTypeMask;
                    retained.observation.sourceMask |= sourceBit;
                    retained.observation.observedArraySliceMask |=
                        sliceMask;
                    if (group) {
                        retained.observation.cascadeMask |=
                            group->cascadeMask;
                    }
                    retained.observation.renderTargetCount =
                        (std::max)(
                            retained.observation.renderTargetCount,
                            renderTargetCount);
                    ++retained.observation.observations;
                    retainDirectionalShadowDepthViewLocked(
                        depthView,
                        resourceIndex,
                        sliceMask);
                    noteDirectionalShadowResourceWriteLocked(
                        retained,
                        producerSequence,
                        sliceMask);
                    if (previousSliceMask !=
                        retained.observation.observedArraySliceMask) {
                        logging::info(
                            "Directional-shadow DSV resource #{} slice coverage advanced: id=0x{:X}, previous=0x{:X}, current=0x{:X}, observedView=[{},{}].",
                            resourceIndex,
                            retained.observation.identity,
                            previousSliceMask,
                            retained.observation.observedArraySliceMask,
                            firstArraySlice,
                            viewArraySize);
                    }
                    if (firstScopedCorrelation) {
                        logging::info(
                            "Correlated retained DSV resource #{} with directional-shadow callsite {}: id=0x{:X}, {}x{}, contextTypes=0x{:X}, cascadeMask=0x{:X}, group=0x{:X}, entries=0x{:X}, cascades={}, groupReadable={}.",
                            resourceIndex,
                            sourceIndex,
                            retained.observation.identity,
                            retained.observation.width,
                            retained.observation.height,
                            retained.observation.contextTypeMask,
                            retained.observation.cascadeMask,
                            group ? group->group : 0u,
                            group ? group->entries : 0u,
                            group ? group->cascadeCount : 0u,
                            group && group->readable);
                    }
                };
            {
                std::scoped_lock lock(captureMutex);
                for (std::size_t index = 0;
                     index < retainedResourceCount;
                     ++index) {
                    auto& retained = retainedResources[index];
                    if (retained.identity.Get() == depthIdentity.Get()) {
                        mergeObservation(retained, index);
                        return;
                    }
                }
                if (retainedResourceCount >= retainedResources.size()) {
                    captureRequested.store(false, std::memory_order_release);
                    outputMergerStrictPassThrough.store(
                        true,
                        std::memory_order_release);
                    logging::info(
                        "Output-merger depth census filled its fixed {}-resource capacity and is now disabled.",
                        retainedResources.size());
                    return;
                }
            }

            const auto srvFormat = shaderResourceFormat(
                textureDescription.Format,
                viewDescription.Format);
            ComPtr<ID3D11ShaderResourceView> shaderResourceView;
            const auto srvResult = createDepthShaderResourceView(
                device,
                depthTexture.Get(),
                textureDescription,
                viewDescription,
                srvFormat,
                false,
                shaderResourceView);
            ComPtr<ID3D11ShaderResourceView>
                fullArrayShaderResourceView;
            auto fullArraySrvResult = srvResult;
            const auto arrayView =
                viewDescription.ViewDimension ==
                    D3D11_DSV_DIMENSION_TEXTURE2DARRAY ||
                viewDescription.ViewDimension ==
                    D3D11_DSV_DIMENSION_TEXTURE2DMSARRAY;
            if (arrayView && textureDescription.ArraySize > 1) {
                fullArraySrvResult = createDepthShaderResourceView(
                    device,
                    depthTexture.Get(),
                    textureDescription,
                    viewDescription,
                    srvFormat,
                    true,
                    fullArrayShaderResourceView);
            } else {
                fullArrayShaderResourceView = shaderResourceView;
            }

            DirectionalShadowResourceSnapshot observation{
                .observed = true,
                .shaderResourceBound =
                    (textureDescription.BindFlags &
                        D3D11_BIND_SHADER_RESOURCE) != 0,
                .shaderResourceViewCreated =
                    SUCCEEDED(srvResult) && shaderResourceView,
                .fullArrayShaderResourceViewCreated =
                    SUCCEEDED(fullArraySrvResult) &&
                    fullArrayShaderResourceView,
                .captureClassMask = captureClassMask,
                .contextTypeMask = contextTypeMask,
                .sourceMask = sourceBit,
                .cascadeMask = group ? group->cascadeMask : 0u,
                .observedArraySliceMask = sliceMask,
                .renderTargetCount = renderTargetCount,
                .firstCaptureWindow = captureWindowCount.load(
                    std::memory_order_acquire),
                .identity = reinterpret_cast<std::uintptr_t>(
                    depthIdentity.Get()),
                .observations = 1,
                .firstProducerSequence = latestProducerSequence.load(
                    std::memory_order_acquire),
                .width = width,
                .height = height,
                .textureFormat = static_cast<std::uint32_t>(
                    textureDescription.Format),
                .bindFlags = textureDescription.BindFlags,
                .sampleCount = textureDescription.SampleDesc.Count,
                .textureArraySize = textureDescription.ArraySize,
                .viewFormat = static_cast<std::uint32_t>(
                    viewDescription.Format),
                .viewDimension = static_cast<std::uint32_t>(
                    viewDescription.ViewDimension),
                .firstArraySlice = firstArraySlice,
                .viewArraySize = viewArraySize,
                .shaderResourceFormat = static_cast<std::uint32_t>(
                    srvFormat),
                .shaderResourceResult = srvResult,
                .fullArrayShaderResourceResult = fullArraySrvResult
            };

            bool inserted{};
            std::size_t resourceIndex{};
            {
                std::scoped_lock lock(captureMutex);
                for (std::size_t index = 0;
                     index < retainedResourceCount;
                     ++index) {
                    auto& retained = retainedResources[index];
                    if (retained.identity.Get() == depthIdentity.Get()) {
                        mergeObservation(retained, index);
                        return;
                    }
                }
                if (retainedResourceCount < retainedResources.size()) {
                    resourceIndex = retainedResourceCount++;
                    retainedResources[resourceIndex] = {
                        .identity = std::move(depthIdentity),
                        .shaderResourceView = std::move(shaderResourceView),
                        .fullArrayShaderResourceView =
                            std::move(fullArrayShaderResourceView),
                        .observation = observation
                    };
                    retainDirectionalShadowDepthViewLocked(
                        depthView,
                        resourceIndex,
                        sliceMask);
                    noteDirectionalShadowResourceWriteLocked(
                        retainedResources[resourceIndex],
                        producerSequence,
                        sliceMask);
                    inserted = true;
                }
            }
            if (!inserted) {
                return;
            }

            logging::info(
                "Bounded output-merger census observed DSV resource #{}: id=0x{:X}, window={}, producerSequence={}, captureClasses=0x{:X}, contextTypes=0x{:X}, sources=0x{:X}, cascadeMask=0x{:X}, renderTargets={}, {}x{}, textureFormat={}, bind=0x{:X}, samples={}, textureArray={}, DSV format={}, dimension={}, slices=[{},{}], observedSliceMask=0x{:X}, SRV format={}, viewCreated={}, viewResult=0x{:08X}, fullArrayCreated={}, fullArrayResult=0x{:08X}; group=0x{:X}, entries=0x{:X}, cascadeCount={}, groupReadable={}.",
                resourceIndex,
                observation.identity,
                observation.firstCaptureWindow,
                observation.firstProducerSequence,
                observation.captureClassMask,
                observation.contextTypeMask,
                observation.sourceMask,
                observation.cascadeMask,
                observation.renderTargetCount,
                observation.width,
                observation.height,
                observation.textureFormat,
                observation.bindFlags,
                observation.sampleCount,
                observation.textureArraySize,
                observation.viewFormat,
                observation.viewDimension,
                observation.firstArraySlice,
                observation.viewArraySize,
                observation.observedArraySliceMask,
                observation.shaderResourceFormat,
                observation.shaderResourceViewCreated,
                static_cast<std::uint32_t>(observation.shaderResourceResult),
                observation.fullArrayShaderResourceViewCreated,
                static_cast<std::uint32_t>(
                    observation.fullArrayShaderResourceResult),
                group ? group->group : 0u,
                group ? group->entries : 0u,
                group ? group->cascadeCount : 0u,
                group && group->readable);
            if (observation.shaderResourceViewCreated &&
                !qualified.exchange(true, std::memory_order_acq_rel)) {
                logging::info(
                    "Captured a shader-readable DSV in the bounded output-merger census; semantic shadow-atlas qualification still depends on dimensions, scheduling correlation, and cascade evidence.");
            }
        }

        void STDMETHODCALLTYPE hookOutputMergerSetRenderTargets(
            ID3D11DeviceContext* context,
            UINT renderTargetCount,
            ID3D11RenderTargetView* const* renderTargetViews,
            ID3D11DepthStencilView* depthStencilView) noexcept
        {
            if (!shadowResourceObservationSuppressed &&
                (directionalShadowFrameTracking.load(
                     std::memory_order_acquire) ||
                    (!outputMergerStrictPassThrough.load(
                         std::memory_order_acquire) &&
                        captureRequested.load(std::memory_order_acquire)))) {
                try {
                    captureDepthBinding(
                        context,
                        renderTargetCount,
                        depthStencilView);
                } catch (const std::exception& error) {
                    logging::error(
                        "Bounded output-merger depth census contained a C++ exception: {}",
                        error.what());
                } catch (...) {
                    logging::error(
                        "Bounded output-merger depth census contained an unknown C++ exception.");
                }
            }
            const auto original = originalOutputMergerFor(context);
            if (original) {
                original(
                    context,
                    renderTargetCount,
                    renderTargetViews,
                    depthStencilView);
            } else if (!outputMergerDispatchFailureLogged.exchange(
                           true,
                           std::memory_order_acq_rel)) {
                logging::critical(
                    "Output-merger detour could not resolve the original implementation for a live context; the call could not be forwarded safely.");
            }
        }

        void STDMETHODCALLTYPE hookPixelShaderSetResources(
            ID3D11DeviceContext* context,
            UINT startSlot,
            UINT viewCount,
            ID3D11ShaderResourceView* const* views) noexcept
        {
            const auto original = originalPixelShaderResourceFor(context);
            if (original) {
                original(context, startSlot, viewCount, views);
                if (!shadowResourceObservationSuppressed &&
                    pixelShaderResourceWitnessEnabled.load(
                        std::memory_order_acquire)) {
                    observeDFLightPixelShaderResourceBinding(
                        context,
                        startSlot,
                        viewCount,
                        views);
                }
            } else if (!pixelShaderResourceDispatchFailureLogged.exchange(
                           true,
                           std::memory_order_acq_rel)) {
                logging::critical(
                    "Pixel-resource detour could not resolve the original implementation for a live context; the call could not be forwarded safely.");
            }
        }

        void STDMETHODCALLTYPE hookPixelShaderSetSamplers(
            ID3D11DeviceContext* context,
            UINT startSlot,
            UINT samplerCount,
            ID3D11SamplerState* const* samplers) noexcept
        {
            const auto original = originalPixelShaderSamplerFor(context);
            if (original) {
                original(context, startSlot, samplerCount, samplers);
                if (!shadowResourceObservationSuppressed &&
                    pixelShaderResourceWitnessEnabled.load(
                        std::memory_order_acquire)) {
                    observeDFLightPixelShaderSamplerBinding(
                        context,
                        startSlot,
                        samplerCount,
                        samplers);
                }
            } else if (!pixelShaderSamplerDispatchFailureLogged.exchange(
                           true,
                           std::memory_order_acq_rel)) {
                logging::critical(
                    "Pixel-sampler detour could not resolve the original implementation for a live context; the call could not be forwarded safely.");
            }
        }

        HRESULT STDMETHODCALLTYPE hookCreatePixelShader(
            ID3D11Device* device,
            const void* bytecode,
            SIZE_T bytecodeLength,
            ID3D11ClassLinkage* classLinkage,
            ID3D11PixelShader** shader) noexcept
        {
            const auto original = pixelShaderCreationDetour.original;
            if (!original) {
                if (!pixelShaderCreationDispatchFailureLogged.exchange(
                        true,
                        std::memory_order_acq_rel)) {
                    logging::critical(
                        "CreatePixelShader detour could not resolve its original implementation; the call could not be forwarded safely.");
                }
                return E_UNEXPECTED;
            }
            const auto selection = selectSunbeamsStereoPixelShader(
                bytecode,
                bytecodeLength);
            auto result = original(
                device,
                selection.bytecode,
                selection.bytecodeLength,
                classLinkage,
                shader);
            const auto replacementResult = result;
            bool stockFallbackAttempted{};
            if (selection.replacementSelected && FAILED(result)) {
                stockFallbackAttempted = true;
                if (shader) {
                    *shader = nullptr;
                }
                result = original(
                    device,
                    bytecode,
                    bytecodeLength,
                    classLinkage,
                    shader);
            }
            recordSunbeamsStereoPixelShaderCreation(
                selection,
                replacementResult,
                stockFallbackAttempted,
                result,
                shader ? *shader : nullptr);
            if (selection.replacementSelected &&
                SUCCEEDED(replacementResult) &&
                shader && *shader) {
                const auto nativeCompositeBytecode =
                    acquireSunbeamsNativeCompositeBytecode();
                ComPtr<ID3D11PixelShader> nativeCompositeShader;
                const auto nativeCompositeResult =
                    nativeCompositeBytecode.bytecode &&
                        nativeCompositeBytecode.bytecodeLength != 0 ?
                    original(
                        device,
                        nativeCompositeBytecode.bytecode,
                        nativeCompositeBytecode.bytecodeLength,
                        nullptr,
                        nativeCompositeShader.GetAddressOf()) :
                    E_NOINTERFACE;
                recordSunbeamsNativeCompositeCreation(
                    nativeCompositeResult,
                    nativeCompositeShader.Get());
            }
            if (!shadowResourceObservationSuppressed &&
                SUCCEEDED(result) && shader && *shader &&
                pixelShaderResourceWitnessEnabled.load(
                    std::memory_order_acquire)) {
                observeDFLightPixelShaderCreated(
                    bytecode,
                    bytecodeLength,
                    *shader);
                observeDFCompositePixelShaderCreated(
                    bytecode,
                    bytecodeLength,
                    *shader);
            }
            return result;
        }

        void STDMETHODCALLTYPE hookPixelShaderSetShader(
            ID3D11DeviceContext* context,
            ID3D11PixelShader* shader,
            ID3D11ClassInstance* const* classInstances,
            UINT classInstanceCount) noexcept
        {
            const auto original = originalPixelShaderBindFor(context);
            if (original) {
                const auto observationEnabled =
                    !shadowResourceObservationSuppressed &&
                    pixelShaderResourceWitnessEnabled.load(
                        std::memory_order_acquire);
                if (observationEnabled) {
                    observeDFCompositePixelShaderTransition(context, shader);
                }
                auto* boundShader = shader;
                if (isSunbeamsStereoPixelShader(shader) &&
                    gfsdkResourceProbeOwnsVisibleFrame(
                        context,
                        currentDepthResourceFrameEpoch())) {
                    boundShader =
                        selectSunbeamsNativeCompositePixelShader(shader);
                }
                const auto nativeHandoff = boundShader != shader;
                observeSunbeamsWorldVolumeTransition(context, boundShader);
                observeSunbeamsPixelShaderTransition(context, boundShader);
                original(
                    context,
                    boundShader,
                    nativeHandoff ? nullptr : classInstances,
                    nativeHandoff ? 0u : classInstanceCount);
                observeGfsdkVisibleOutputPixelShaderBinding(
                    context,
                    boundShader);
                observeSunbeamsPixelShaderBinding(context, boundShader);
                observeSunbeamsWorldVolumePixelShaderBinding(
                    context,
                    boundShader);
                if (observationEnabled) {
                    observeDFLightPixelShaderBinding(context, boundShader);
                    observeDFCompositePixelShaderBinding(
                        context,
                        boundShader);
                }
            } else if (!pixelShaderBindDispatchFailureLogged.exchange(
                           true,
                           std::memory_order_acq_rel)) {
                logging::critical(
                    "PSSetShader detour could not resolve the original implementation for a live context; the call could not be forwarded safely.");
            }
        }

        void STDMETHODCALLTYPE hookDrawIndexed(
            ID3D11DeviceContext* context,
            UINT indexCount,
            UINT startIndexLocation,
            INT baseVertexLocation) noexcept
        {
            const auto original = originalDrawIndexedFor(context);
            if (original) {
                observeSunbeamsDraw(
                    context,
                    SunbeamsDrawMethod::drawIndexed);
                {
                    ScopedGfsdkVisibleOutputBinding nativeOutputBinding(
                        context);
                    ScopedSunbeamsWorldVolumeBinding worldVolumeBinding(
                        context);
                    original(
                        context,
                        indexCount,
                        startIndexLocation,
                        baseVertexLocation);
                }
                if (!shadowResourceObservationSuppressed &&
                    pixelShaderResourceWitnessEnabled.load(
                        std::memory_order_acquire)) {
                    observeDFLightDrawCompletion(
                        context,
                        DFLightDrawMethod::drawIndexed);
                    observeDFCompositeDrawCompletion(
                        context,
                        static_cast<std::uint32_t>(
                            DFLightDrawMethod::drawIndexed));
                }
            } else if (!drawIndexedDispatchFailureLogged.exchange(
                           true,
                           std::memory_order_acq_rel)) {
                logging::critical(
                    "DrawIndexed detour could not resolve the original implementation for a live context; the call could not be forwarded safely.");
            }
        }

        void STDMETHODCALLTYPE hookDraw(
            ID3D11DeviceContext* context,
            UINT vertexCount,
            UINT startVertexLocation) noexcept
        {
            const auto original = originalDrawFor(context);
            if (original) {
                observeSunbeamsDraw(
                    context,
                    SunbeamsDrawMethod::draw);
                {
                    ScopedGfsdkVisibleOutputBinding nativeOutputBinding(
                        context);
                    ScopedSunbeamsWorldVolumeBinding worldVolumeBinding(
                        context);
                    original(context, vertexCount, startVertexLocation);
                }
                if (!shadowResourceObservationSuppressed &&
                    pixelShaderResourceWitnessEnabled.load(
                        std::memory_order_acquire)) {
                    observeDFLightDrawCompletion(
                        context,
                        DFLightDrawMethod::draw);
                    observeDFCompositeDrawCompletion(
                        context,
                        static_cast<std::uint32_t>(DFLightDrawMethod::draw));
                }
            } else if (!drawDispatchFailureLogged.exchange(
                           true,
                           std::memory_order_acq_rel)) {
                logging::critical(
                    "Draw detour could not resolve the original implementation for a live context; the call could not be forwarded safely.");
            }
        }

        void STDMETHODCALLTYPE hookDrawIndexedInstanced(
            ID3D11DeviceContext* context,
            UINT indexCountPerInstance,
            UINT instanceCount,
            UINT startIndexLocation,
            INT baseVertexLocation,
            UINT startInstanceLocation) noexcept
        {
            const auto original = originalDrawIndexedInstancedFor(context);
            if (original) {
                observeSunbeamsDraw(
                    context,
                    SunbeamsDrawMethod::drawIndexedInstanced);
                {
                    ScopedGfsdkVisibleOutputBinding nativeOutputBinding(
                        context);
                    ScopedSunbeamsWorldVolumeBinding worldVolumeBinding(
                        context);
                    original(
                        context,
                        indexCountPerInstance,
                        instanceCount,
                        startIndexLocation,
                        baseVertexLocation,
                        startInstanceLocation);
                }
                if (!shadowResourceObservationSuppressed &&
                    pixelShaderResourceWitnessEnabled.load(
                        std::memory_order_acquire)) {
                    observeDFLightDrawCompletion(
                        context,
                        DFLightDrawMethod::drawIndexedInstanced);
                    observeDFCompositeDrawCompletion(
                        context,
                        static_cast<std::uint32_t>(
                            DFLightDrawMethod::drawIndexedInstanced));
                }
            } else if (!drawIndexedInstancedDispatchFailureLogged.exchange(
                           true,
                           std::memory_order_acq_rel)) {
                logging::critical(
                    "DrawIndexedInstanced detour could not resolve the original implementation for a live context; the call could not be forwarded safely.");
            }
        }

        void STDMETHODCALLTYPE hookDrawInstanced(
            ID3D11DeviceContext* context,
            UINT vertexCountPerInstance,
            UINT instanceCount,
            UINT startVertexLocation,
            UINT startInstanceLocation) noexcept
        {
            const auto original = originalDrawInstancedFor(context);
            if (original) {
                observeSunbeamsDraw(
                    context,
                    SunbeamsDrawMethod::drawInstanced);
                {
                    ScopedGfsdkVisibleOutputBinding nativeOutputBinding(
                        context);
                    ScopedSunbeamsWorldVolumeBinding worldVolumeBinding(
                        context);
                    original(
                        context,
                        vertexCountPerInstance,
                        instanceCount,
                        startVertexLocation,
                        startInstanceLocation);
                }
                if (!shadowResourceObservationSuppressed &&
                    pixelShaderResourceWitnessEnabled.load(
                        std::memory_order_acquire)) {
                    observeDFLightDrawCompletion(
                        context,
                        DFLightDrawMethod::drawInstanced);
                    observeDFCompositeDrawCompletion(
                        context,
                        static_cast<std::uint32_t>(
                            DFLightDrawMethod::drawInstanced));
                }
            } else if (!drawInstancedDispatchFailureLogged.exchange(
                           true,
                           std::memory_order_acq_rel)) {
                logging::critical(
                    "DrawInstanced detour could not resolve the original implementation for a live context; the call could not be forwarded safely.");
            }
        }

        class ScopedDirectionalShadowCapture final
        {
        public:
            ScopedDirectionalShadowCapture(
                std::uint32_t sourceIndex,
                const GroupObservation& group) noexcept :
                previous_(activeDirectionalShadowScope),
                current_{
                    .sourceIndex = sourceIndex,
                    .group = std::addressof(group)
                }
            {
                activeDirectionalShadowScope = std::addressof(current_);
            }

            ~ScopedDirectionalShadowCapture()
            {
                activeDirectionalShadowScope = previous_;
            }

            ScopedDirectionalShadowCapture(
                const ScopedDirectionalShadowCapture&) = delete;
            ScopedDirectionalShadowCapture& operator=(
                const ScopedDirectionalShadowCapture&) = delete;

        private:
            const ActiveDirectionalShadowScope* previous_{};
            ActiveDirectionalShadowScope current_{};
        };

        void rearmCaptureForLateDirectionalShadow() noexcept
        {
            if (captureRequested.load(std::memory_order_acquire) ||
                !timedOut.load(std::memory_order_acquire)) {
                return;
            }
            bool expected{};
            if (!correlationRearmed.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel,
                    std::memory_order_acquire)) {
                return;
            }

            captureAttempts.store(0, std::memory_order_relaxed);
            timedOut.store(false, std::memory_order_release);
            outputMergerStrictPassThrough.store(
                false,
                std::memory_order_release);
            const auto window = captureWindowCount.fetch_add(
                1,
                std::memory_order_acq_rel) + 1;
            captureRequested.store(true, std::memory_order_release);
            logging::info(
                "Rearmed bounded output-merger census window {} at the first late directional-shadow producer invocation; retained resource identities remain available for exact scoped correlation.",
                window);
        }

        [[nodiscard]] std::uint32_t observeDirectionalShadowScheduling(
            std::uint32_t sourceIndex) noexcept
        {
            if (!threadedRendererPredicate ||
                !immediateExecutionPredicate ||
                !secondaryCommandMode) {
                return directionalShadowSchedulingPathCount;
            }
            const auto threadedRenderer =
                threadedRendererPredicate() != 0;
            const auto immediateExecutionEligible =
                immediateExecutionPredicate() != 0;
            const auto secondaryMode = secondaryCommandMode();
            const std::uint32_t path = immediateExecutionEligible ?
                (secondaryMode != 0 ? 1u : 0u) :
                (threadedRenderer ? 2u : 3u);
            schedulingPathCounts[path].fetch_add(
                1,
                std::memory_order_relaxed);
            {
                std::scoped_lock lock(captureMutex);
                lastThreadedRenderer = threadedRenderer;
                lastImmediateExecutionEligible =
                    immediateExecutionEligible;
                lastSecondaryCommandMode = secondaryMode;
            }
            const auto pathBit = 1u << path;
            const auto previous = schedulingPathMask.fetch_or(
                pathBit,
                std::memory_order_acq_rel);
            if ((previous & pathBit) == 0) {
                logging::info(
                    "Directional-shadow scheduling path {} first observed at callsite {}: threadedRenderer={}, immediateExecutionEligible={}, secondaryMode={}; paths [stackDirect, alternateDirect, queued, incomingDirect].",
                    path,
                    sourceIndex,
                    threadedRenderer,
                    immediateExecutionEligible,
                    secondaryMode);
            }
            return path;
        }

        void logExecutorObservationIfNeeded(
            std::uint32_t schedulingPath,
            std::uint32_t sourceIndex,
            const GroupObservation& group) noexcept
        {
            if (!group.readable ||
                schedulingPath >= directionalShadowSchedulingPathCount) {
                return;
            }
            const auto pathBit = 1u << schedulingPath;
            const auto previous = executorObservationPathMask.fetch_or(
                pathBit,
                std::memory_order_acq_rel);
            if ((previous & pathBit) != 0) {
                return;
            }

            logging::info(
                "Directional-shadow executor group first observed on scheduling path {} at callsite {}: group=0x{:X}, commandContext=0x{:X}, entries=0x{:X}, cascadeMask=0x{:X}, cascades={}.",
                schedulingPath,
                sourceIndex,
                group.group,
                group.commandContext,
                group.entries,
                group.cascadeMask,
                group.cascadeCount);
            for (std::uint32_t index = 0;
                 index < group.cascadeCount;
                 ++index) {
                const auto& cascade = group.cascades[index];
                const auto& primary = cascade.primaryExecutor;
                const auto& secondary = cascade.secondaryExecutor;
                logCascadeTransformObservation(
                    "producer",
                    index,
                    cascade);
                logging::info(
                    "Directional-shadow executor cascade {}: primary=[object=0x{:X},vtable=0x{:X},dispatch=0x{:X},readable={},executable={},owned={}], secondary=[object=0x{:X},vtable=0x{:X},dispatch=0x{:X},readable={},executable={},owned={}].",
                    index,
                    primary.object,
                    primary.vtable,
                    primary.dispatchTarget,
                    primary.readable,
                    primary.dispatchExecutable,
                    primary.dispatchOwnedByExecutable,
                    secondary.object,
                    secondary.vtable,
                    secondary.dispatchTarget,
                    secondary.readable,
                    secondary.dispatchExecutable,
                    secondary.dispatchOwnedByExecutable);
            }
        }

        void captureCompletedCascadeProjection(
            std::uint32_t sourceIndex,
            std::uint64_t producerSequence,
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            bool dflightProjectionBeforeAvailable,
            std::uint64_t dflightProjectionBeforeCaptureId,
            bool dflightProjectionAfterAvailable,
            const DFLightShadowProjectionSnapshot&
                dflightProjectionAfter) noexcept
        {
            GroupObservation completedGroup;
            if (!observeGroup(
                    group,
                    commandContext,
                    cascadeMask,
                    completedGroup)) {
                return;
            }
            const auto populated = std::any_of(
                completedGroup.cascades.begin(),
                completedGroup.cascades.begin() + completedGroup.cascadeCount,
                [](const auto& cascade) {
                    return cascade.active &&
                        cascade.nativeProjectionPopulated;
                });
            if (!populated) {
                return;
            }

            recordGroupObservation(sourceIndex, completedGroup);
            {
                std::scoped_lock lock(captureMutex);
                pendingCompletedGroup = completedGroup;
                pendingCompletedGroupSequence = producerSequence;
                pendingCompletedSourceIndex = sourceIndex;
                tryPublishDirectionalShadowFrameLocked(producerSequence);
            }
            bool expected{};
            if (!postRenderCascadeProjectionCaptured.compare_exchange_strong(
                    expected,
                    true,
                    std::memory_order_acq_rel,
                    std::memory_order_acquire)) {
                return;
            }

            logging::info(
                "Captured populated native cascade projections after the retained directional-shadow renderer returned: group=0x{:X}, entries=0x{:X}, cascadeMask=0x{:X}, cascades={}.",
                completedGroup.group,
                completedGroup.entries,
                completedGroup.cascadeMask,
                completedGroup.cascadeCount);
            for (std::uint32_t index = 0;
                 index < completedGroup.cascadeCount;
                 ++index) {
                logCascadeTransformObservation(
                    "post-render",
                    index,
                    completedGroup.cascades[index]);
            }
            const auto dflightProjectionAdvanced =
                dflightProjectionBeforeAvailable &&
                dflightProjectionAfterAvailable &&
                dflightProjectionAfter.captureId >
                    dflightProjectionBeforeCaptureId;
            logging::info(
                "Directional-shadow/DFLight synchronized projection packet: before=[available={},captureId={}], after=[available={},stable={},captureId={}], advancedDuringRetainedRender={}, descriptor=0x{:08X}, matrixMasks=[finite=0x{:X},nonZero=0x{:X}], shadowResourceIndex={}, originValid={}, origins=[[{},{},{}],[{},{},{}]].",
                dflightProjectionBeforeAvailable,
                dflightProjectionBeforeCaptureId,
                dflightProjectionAfterAvailable,
                dflightProjectionAfter.stable,
                dflightProjectionAfter.captureId,
                dflightProjectionAdvanced,
                dflightProjectionAfter.descriptor,
                dflightProjectionAfter.matrixFiniteMask,
                dflightProjectionAfter.matrixNonZeroMask,
                dflightProjectionAfter.qualifiedShadowResourceIndex,
                dflightProjectionAfter.originValid,
                dflightProjectionAfter.origin[0][0],
                dflightProjectionAfter.origin[0][1],
                dflightProjectionAfter.origin[0][2],
                dflightProjectionAfter.origin[1][0],
                dflightProjectionAfter.origin[1][1],
                dflightProjectionAfter.origin[1][2]);
            if (!dflightProjectionAfterAvailable) {
                return;
            }
            const auto reconstructionComparison =
                compareDFLightProjectionReconstruction(
                    completedGroup,
                    dflightProjectionAfter);
            logging::info(
                "Directional-shadow/DFLight reconstruction comparator: comparable={}, producerValid={}, comparedCascadeMask=0x{:X}, coefficients={}, finite={}, withinTolerance={}, tolerances=[absolute={},relative={}], maximumAbsoluteError={}, maximumToleranceRatio={}, worst=[eye={},cascade={},row={},column={},reconstructed={},captured={}].",
                reconstructionComparison.comparable,
                dflightProjectionAfter.producer.valid,
                reconstructionComparison.comparedCascadeMask,
                reconstructionComparison.coefficientCount,
                reconstructionComparison.finite,
                reconstructionComparison.withinTolerance,
                projectionReconstructionAbsoluteTolerance,
                projectionReconstructionRelativeTolerance,
                reconstructionComparison.maximumAbsoluteError,
                reconstructionComparison.maximumToleranceRatio,
                reconstructionComparison.worstEye,
                reconstructionComparison.worstCascade,
                reconstructionComparison.worstRow,
                reconstructionComparison.worstColumn,
                reconstructionComparison.worstReconstructed,
                reconstructionComparison.worstCaptured);

            GfsdkDirectionalShadowSource gfsdkSource{};
            gfsdkSource.valid = reconstructionComparison.comparable &&
                reconstructionComparison.finite &&
                reconstructionComparison.withinTolerance;
            gfsdkSource.cascadeMask =
                completedGroup.cascadeMask;
            gfsdkSource.availableCascadeCount =
                (std::min)(
                    completedGroup.cascadeCount,
                    static_cast<std::uint32_t>(
                        gfsdkSource.textureProjections.size()));
            for (std::size_t cascade = 0;
                 cascade < gfsdkSource.availableCascadeCount;
                 ++cascade) {
                const auto& completedCascade =
                    completedGroup.cascades[cascade];
                gfsdkSource.projectionPopulated[cascade] =
                    completedCascade.active &&
                    completedCascade.nativeProjectionPopulated;
                gfsdkSource.textureProjections[cascade] =
                    completedCascade.nativeProjection;
            }

            Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shadowView;
            Microsoft::WRL::ComPtr<ID3D11Resource> shadowResource;
            Microsoft::WRL::ComPtr<ID3D11Texture2D> shadowTexture;
            D3D11_SHADER_RESOURCE_VIEW_DESC viewDescription{};
            D3D11_TEXTURE2D_DESC textureDescription{};
            if (acquireQualifiedDFLightShadowResource(
                    dflightProjectionAfter.qualifiedShadowResourceIndex,
                    shadowView) &&
                shadowView) {
                shadowView->GetDesc(&viewDescription);
                shadowView->GetResource(&shadowResource);
                if (shadowResource &&
                    SUCCEEDED(shadowResource.As(&shadowTexture)) &&
                    shadowTexture) {
                    shadowTexture->GetDesc(&textureDescription);
                    const auto activeCascadeCount =
                        static_cast<std::uint32_t>(
                            std::popcount(gfsdkSource.cascadeMask));
                    gfsdkSource.resourceContractValid =
                        textureDescription.Width == 8192 &&
                        textureDescription.Height == 8192 &&
                        textureDescription.ArraySize >= activeCascadeCount &&
                        textureDescription.ArraySize <= dFLightCascadeCount &&
                        textureDescription.MipLevels == 1 &&
                        textureDescription.Format == DXGI_FORMAT_R16_TYPELESS &&
                        textureDescription.SampleDesc.Count == 1 &&
                        (textureDescription.BindFlags &
                            D3D11_BIND_SHADER_RESOURCE) != 0 &&
                        viewDescription.Format == DXGI_FORMAT_R16_UNORM &&
                        viewDescription.ViewDimension ==
                            D3D11_SRV_DIMENSION_TEXTURE2DARRAY &&
                        viewDescription.Texture2DArray.FirstArraySlice == 0 &&
                        viewDescription.Texture2DArray.ArraySize ==
                            textureDescription.ArraySize;
                    gfsdkSource.textureWidth = textureDescription.Width;
                    gfsdkSource.textureHeight = textureDescription.Height;
                    gfsdkSource.textureArraySize =
                        textureDescription.ArraySize;
                    gfsdkSource.firstArraySlice =
                        viewDescription.Texture2DArray.FirstArraySlice;
                    gfsdkSource.viewArraySize =
                        viewDescription.Texture2DArray.ArraySize;
                }
            }
            const auto gfsdkShadowDescriptor =
                assembleGfsdkShadowMapDesc(gfsdkSource);
            logging::info(
                "GFSDK ShadowMapDesc assembly: valid={}, status={}, layout={}, dimensions={}x{}, activeCascades={}, sourceMask=0x{:X}, resourceContract={}, resourceIndex={}, sliceRange=[{},{}], conversionError=[{},{},{},{}]/ratio=[{},{},{},{}].",
                gfsdkShadowDescriptor.valid,
                gfsdkShadowMapDescStatusName(
                    gfsdkShadowDescriptor.status),
                gfsdkShadowDescriptor.descriptor.layout,
                gfsdkShadowDescriptor.descriptor.textureWidth,
                gfsdkShadowDescriptor.descriptor.textureHeight,
                gfsdkShadowDescriptor.activeCascadeCount,
                gfsdkShadowDescriptor.sourceCascadeMask,
                gfsdkSource.resourceContractValid,
                dflightProjectionAfter.qualifiedShadowResourceIndex,
                gfsdkSource.firstArraySlice,
                gfsdkSource.viewArraySize,
                gfsdkShadowDescriptor.conversionError[0],
                gfsdkShadowDescriptor.conversionError[1],
                gfsdkShadowDescriptor.conversionError[2],
                gfsdkShadowDescriptor.conversionError[3],
                gfsdkShadowDescriptor.conversionToleranceRatio[0],
                gfsdkShadowDescriptor.conversionToleranceRatio[1],
                gfsdkShadowDescriptor.conversionToleranceRatio[2],
                gfsdkShadowDescriptor.conversionToleranceRatio[3]);
            if (gfsdkShadowDescriptor.valid) {
                for (std::size_t cascade = 0;
                     cascade <
                         gfsdkShadowDescriptor.activeCascadeCount;
                     ++cascade) {
                    const auto& record =
                        gfsdkShadowDescriptor.descriptor.records[cascade];
                    logging::info(
                        "GFSDK ShadowMapDesc cascade {}: viewport=[{},{},{}x{}], arrayIndex={}, clipProjectionRows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]].",
                        cascade,
                        record.viewportX,
                        record.viewportY,
                        record.viewportWidth,
                        record.viewportHeight,
                        record.arrayIndex,
                        record.lightProjection[0],
                        record.lightProjection[1],
                        record.lightProjection[2],
                        record.lightProjection[3],
                        record.lightProjection[4],
                        record.lightProjection[5],
                        record.lightProjection[6],
                        record.lightProjection[7],
                        record.lightProjection[8],
                        record.lightProjection[9],
                        record.lightProjection[10],
                        record.lightProjection[11],
                        record.lightProjection[12],
                        record.lightProjection[13],
                        record.lightProjection[14],
                        record.lightProjection[15]);
                }
            }
            GfsdkLightDescAssembly directionalLight;
            GfsdkDirectionalPassAssembly directionalPass;
            if (gfsdkShadowDescriptor.valid && shadowView &&
                acquireGfsdkDirectionalProbeInputs(
                    directionalLight,
                    directionalPass)) {
                stageGfsdkVolumeProbe(
                    gfsdkShadowDescriptor,
                    shadowView.Get(),
                    directionalLight,
                    directionalPass);
            }
            const auto pairedCascadeCount = std::min(
                static_cast<std::size_t>(completedGroup.cascadeCount),
                dFLightCascadeCount);
            for (std::size_t cascade = 0;
                 cascade < pairedCascadeCount;
                 ++cascade) {
                if (!completedGroup.cascades[cascade].active ||
                    !completedGroup.cascades[cascade]
                         .nativeProjectionPopulated) {
                    continue;
                }
                for (std::size_t eye = 0; eye < dFLightEyeCount; ++eye) {
                    const auto& rows =
                        dflightProjectionAfter.matrices[eye][cascade];
                    logging::info(
                        "Directional-shadow/DFLight synchronized matrix eye {} cascade {}: rows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]].",
                        eye,
                        cascade,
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

        void invokeDirectionalShadowHook(
            std::uint32_t sourceIndex,
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            std::uintptr_t renderMode) noexcept
        {
            const auto producerSequence = hookInvocations.fetch_add(
                1,
                std::memory_order_relaxed) + 1;
            latestProducerSequence.store(
                producerSequence,
                std::memory_order_release);
            rearmCaptureForLateDirectionalShadow();
            const auto schedulingPath =
                observeDirectionalShadowScheduling(sourceIndex);
            GroupObservation groupObservation;
            if (captureRequested.load(std::memory_order_acquire)) {
                try {
                    (void)observeGroup(
                        group,
                        commandContext,
                        cascadeMask,
                        groupObservation);
                    recordGroupObservation(
                        sourceIndex,
                        groupObservation);
                    logExecutorObservationIfNeeded(
                        schedulingPath,
                        sourceIndex,
                        groupObservation);
                    if (!outputMergerDetourInstalled.load(
                            std::memory_order_acquire) &&
                        !outputMergerInstallAttempted.load(
                            std::memory_order_acquire)) {
                        (void)installOutputMergerDetourIfReady();
                    }
                } catch (const std::exception& error) {
                    logging::error(
                        "Directional-shadow scope preparation contained a C++ exception: {}",
                        error.what());
                } catch (...) {
                    logging::error(
                        "Directional-shadow scope preparation contained an unknown C++ exception.");
                }
            }

            const ScopedDirectionalShadowCapture captureScope(
                sourceIndex,
                groupObservation);
            if (originalDirectionalShadowRender) {
                DFLightShadowProjectionSnapshot dflightProjectionBefore;
                const auto dflightProjectionBeforeAvailable =
                    !postRenderCascadeProjectionCaptured.load(
                        std::memory_order_acquire) &&
                    acquireDFLightShadowProjection(
                        dflightProjectionBefore);
                originalDirectionalShadowRender(
                    group,
                    commandContext,
                    cascadeMask,
                    renderMode);
                DFLightShadowProjectionSnapshot dflightProjectionAfter;
                const auto dflightProjectionAfterAvailable =
                    !postRenderCascadeProjectionCaptured.load(
                        std::memory_order_acquire) &&
                    acquireDFLightShadowProjection(
                        dflightProjectionAfter);
                captureCompletedCascadeProjection(
                    sourceIndex,
                    producerSequence,
                    group,
                    commandContext,
                    cascadeMask,
                    dflightProjectionBeforeAvailable,
                    dflightProjectionBefore.captureId,
                    dflightProjectionAfterAvailable,
                    dflightProjectionAfter);
            }
        }

        void hookDirectionalShadow0(
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            std::uintptr_t renderMode) noexcept
        {
            invokeDirectionalShadowHook(
                0,
                group,
                commandContext,
                cascadeMask,
                renderMode);
        }

        void hookDirectionalShadow1(
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            std::uintptr_t renderMode) noexcept
        {
            invokeDirectionalShadowHook(
                1,
                group,
                commandContext,
                cascadeMask,
                renderMode);
        }

        void hookDirectionalShadow2(
            std::uintptr_t group,
            std::uintptr_t commandContext,
            std::uint32_t cascadeMask,
            std::uintptr_t renderMode) noexcept
        {
            invokeDirectionalShadowHook(
                2,
                group,
                commandContext,
                cascadeMask,
                renderMode);
        }

        constexpr std::array<
            RenderDirectionalShadows,
            directionalShadowCallsiteCount>
            directionalShadowHooks{
                hookDirectionalShadow0,
                hookDirectionalShadow1,
                hookDirectionalShadow2
            };

        [[nodiscard]] bool rollbackAllCallPatches() noexcept
        {
            bool restored = true;
            for (std::size_t remaining = callPatches.size();
                 remaining > 0;
                 --remaining) {
                restored = callPatches[remaining - 1].rollback() && restored;
            }
            restored = cascadeProjectionBuilderPatch.rollback() && restored;
            return restored;
        }

        [[nodiscard]] bool matchesCascadeTransformContract(
            std::uintptr_t moduleBase) noexcept
        {
            return runtime::matchesProcessBytes(
                       moduleBase + cascadeProducerRva,
                       cascadeProducerIdentity) &&
                runtime::matchesProcessBytes(
                    moduleBase + cascadeSplitWriteRva,
                    cascadeSplitWriteIdentity) &&
                runtime::matchesProcessBytes(
                    moduleBase + cascadeBoundsWriteRva,
                    cascadeBoundsWriteIdentity) &&
                runtime::matchesProcessBytes(
                    moduleBase + cascadeCameraTransformWriteRva,
                    cascadeCameraTransformWriteIdentity) &&
                runtime::matchesProcessBytes(
                    moduleBase + cascadeQuantizationWriteRva,
                    cascadeQuantizationWriteIdentity) &&
                runtime::matchesProcessBytes(
                    moduleBase + cascadeCameraCropWriteRva,
                    cascadeCameraCropWriteIdentity) &&
                runtime::matchesProcessBytes(
                    moduleBase + cascadeProjectionBuilderCallRva,
                    cascadeProjectionBuilderCallIdentity) &&
                runtime::matchesProcessBytes(
                    moduleBase + cascadeProjectionBasisReadRva,
                    cascadeProjectionBasisReadIdentity) &&
                runtime::matchesProcessBytes(
                    moduleBase + cascadeProjectionPositionReadRva,
                    cascadeProjectionPositionReadIdentity) &&
                runtime::matchesProcessBytes(
                    moduleBase + cascadeProjectionStoreRva,
                    cascadeProjectionStoreIdentity);
        }
    }

    ScopedShadowResourceObservationSuppression::
        ScopedShadowResourceObservationSuppression() noexcept :
        previous_(shadowResourceObservationSuppressed)
    {
        shadowResourceObservationSuppressed = true;
    }

    ScopedShadowResourceObservationSuppression::
        ~ScopedShadowResourceObservationSuppression() noexcept
    {
        shadowResourceObservationSuppressed = previous_;
    }

    bool installShadowResourceDiagnostic() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        if (installed.load(std::memory_order_acquire)) {
            return true;
        }
        if (!REL::Module::IsVR() ||
            REL::Module::get().version() != F4SE::RUNTIME_VR_1_2_72) {
            return false;
        }

        try {
            const auto moduleBase = REL::Module::get().base();
            directionalShadowRenderTarget =
                moduleBase + directionalShadowRenderRva;
            cascadeProjectionBuilderTarget =
                moduleBase + cascadeProjectionBuilderRva;
            cascadeProjectionBuilderCallsite =
                moduleBase + cascadeProjectionBuilderInstructionRva;
            if (!runtime::matchesProcessBytes(
                    directionalShadowRenderTarget,
                    directionalShadowRenderPrologue)) {
                logging::critical(
                    "FO4VR directional-shadow render identity gate failed; no callsite was patched.");
                return false;
            }
            if (!runtime::matchesProcessBytes(
                    cascadeProjectionBuilderCallsite,
                    originalCascadeProjectionBuilderCall) ||
                !runtime::callTargets(
                    cascadeProjectionBuilderCallsite,
                    cascadeProjectionBuilderTarget)) {
                logging::critical(
                    "FO4VR directional cascade projection-builder call identity gate failed; no callsite was patched.");
                return false;
            }
            if (!matchesCascadeTransformContract(moduleBase)) {
                logging::critical(
                    "FO4VR directional cascade transform/split identity gate failed; no callsite was patched.");
                return false;
            }
            cascadeTransformContractVerified.store(
                true,
                std::memory_order_release);
            const auto threadedPredicateAddress =
                moduleBase + threadedRendererPredicateRva;
            const auto immediatePredicateAddress =
                moduleBase + immediateExecutionPredicateRva;
            const auto secondaryModeAddress =
                moduleBase + secondaryCommandModeRva;
            if (!runtime::matchesProcessBytes(
                    threadedPredicateAddress,
                    threadedRendererPredicateIdentity) ||
                !runtime::matchesProcessBytes(
                    immediatePredicateAddress,
                    immediateExecutionPredicateIdentity) ||
                !runtime::matchesProcessBytes(
                    secondaryModeAddress,
                    secondaryCommandModeIdentity)) {
                logging::critical(
                    "FO4VR directional-shadow scheduling predicate identity gate failed; no callsite was patched.");
                return false;
            }
            threadedRendererPredicate =
                reinterpret_cast<RendererBytePredicate>(
                    threadedPredicateAddress);
            immediateExecutionPredicate =
                reinterpret_cast<RendererBytePredicate>(
                    immediatePredicateAddress);
            secondaryCommandMode =
                reinterpret_cast<RendererBytePredicate>(
                    secondaryModeAddress);

            for (std::size_t index = 0;
                 index < renderCallsites.size();
                 ++index) {
                const auto callsite = moduleBase + renderCallsiteRvas[index];
                renderCallsites[index] = callsite;
                const auto guarded =
                    callsite >= callsitePrefixSize &&
                    runtime::matchesProcessBytes(
                        callsite - callsitePrefixSize,
                        renderCallsiteBoundaries[index]) &&
                    runtime::callTargets(
                        callsite,
                        directionalShadowRenderTarget);
                if (!guarded) {
                    logging::critical(
                        "FO4VR directional-shadow callsite {} identity gate failed; no callsite was patched.",
                        index);
                    return false;
                }
                callPatches[index].configure(
                    callsite,
                    originalRenderCalls[index]);
            }

            originalDirectionalShadowRender =
                reinterpret_cast<RenderDirectionalShadows>(
                    directionalShadowRenderTarget);
            originalCascadeProjectionBuilder =
                reinterpret_cast<BuildCascadeProjection>(
                    cascadeProjectionBuilderTarget);
            cascadeProjectionBuilderPatch.configure(
                cascadeProjectionBuilderCallsite,
                originalCascadeProjectionBuilderCall);
            cascadeProjectionBuilderPatch.markPotentiallyInstalled();
            const auto originalProjectionBuilder =
                F4SE::GetTrampoline().write_call<5>(
                    cascadeProjectionBuilderCallsite,
                    hookCascadeProjectionBuilder);
            if (originalProjectionBuilder !=
                    cascadeProjectionBuilderTarget ||
                !cascadeProjectionBuilderPatch.captureInstalledBytes()) {
                const auto restored = rollbackAllCallPatches();
                if (!restored) {
                    logging::critical(
                        "Directional cascade projection-builder hook could not be rolled back; retaining DLL residency.");
                }
                return false;
            }
            for (std::size_t index = 0;
                 index < renderCallsites.size();
                 ++index) {
                callPatches[index].markPotentiallyInstalled();
                const auto original =
                    F4SE::GetTrampoline().write_call<5>(
                        renderCallsites[index],
                        directionalShadowHooks[index]);
                const auto captured =
                    callPatches[index].captureInstalledBytes();
                if (original != directionalShadowRenderTarget ||
                    !captured) {
                    const auto restored = rollbackAllCallPatches();
                    if (!restored) {
                        logging::critical(
                            "Directional-shadow hooks could not be rolled back; retaining DLL residency.");
                    }
                    return false;
                }
            }

            captureRequested.store(true, std::memory_order_release);
            installed.store(true, std::memory_order_release);
            logging::info(
                "Installed guarded FO4VR directional-shadow resource diagnostic: target=0x{:X}, calls=[0x{:X},0x{:X},0x{:X}], projectionBuilder=[target=0x{:X},call=0x{:X}], globalDepthBindBudget={}.",
                directionalShadowRenderTarget,
                renderCallsites[0],
                renderCallsites[1],
                renderCallsites[2],
                cascadeProjectionBuilderTarget,
                cascadeProjectionBuilderCallsite,
                maximumCaptureAttempts);
            return true;
        } catch (const std::exception& error) {
            const auto restored = rollbackAllCallPatches();
            logging::critical(
                "Directional-shadow hook installation threw an exception (restored={}): {}",
                restored,
                error.what());
        } catch (...) {
            const auto restored = rollbackAllCallPatches();
            logging::critical(
                "Directional-shadow hook installation threw an unknown exception (restored={}).",
                restored);
        }
        return false;
    }

    bool prepareShadowResourceDiagnostic() noexcept
    {
        if (!installed.load(std::memory_order_acquire) ||
            !captureRequested.load(std::memory_order_acquire)) {
            return false;
        }
        try {
            return installOutputMergerDetourIfReady();
        } catch (const std::exception& error) {
            logging::critical(
                "Output-merger diagnostic preparation contained a C++ exception: {}",
                error.what());
        } catch (...) {
            logging::critical(
                "Output-merger diagnostic preparation contained an unknown C++ exception.");
        }
        return false;
    }

    bool ownsShadowResourceDiagnosticHooks() noexcept
    {
        std::scoped_lock lock(lifecycleMutex);
        const auto callsitesOwned = std::all_of(
                callPatches.begin(),
                callPatches.end(),
                [](const auto& patch) { return patch.ownsCode(); }) &&
            cascadeProjectionBuilderPatch.ownsCode();
        const auto outputMergerOwned =
            !outputMergerDetourInstalled.load(
                std::memory_order_acquire) ||
            outputMergerDetourPatchesOwned();
        const auto pixelShaderResourceOwned =
            !pixelShaderResourceDetourInstalled.load(
                std::memory_order_acquire) ||
            outputMergerDetourPatchesOwned();
        const auto pixelShaderSamplerOwned =
            !pixelShaderSamplerDetourInstalled.load(
                std::memory_order_acquire) ||
            outputMergerDetourPatchesOwned();
        const auto pixelShaderCreationOwned =
            !pixelShaderCreationDetourInstalled.load(
                std::memory_order_acquire) ||
            outputMergerDetourPatchesOwned();
        const auto pixelShaderBindOwned =
            !pixelShaderBindDetourInstalled.load(
                std::memory_order_acquire) ||
            outputMergerDetourPatchesOwned();
        const auto drawIndexedOwned =
            !drawIndexedDetourInstalled.load(
                std::memory_order_acquire) ||
            outputMergerDetourPatchesOwned();
        const auto drawOwned =
            !drawDetourInstalled.load(std::memory_order_acquire) ||
            outputMergerDetourPatchesOwned();
        const auto drawIndexedInstancedOwned =
            !drawIndexedInstancedDetourInstalled.load(
                std::memory_order_acquire) ||
            outputMergerDetourPatchesOwned();
        const auto drawInstancedOwned =
            !drawInstancedDetourInstalled.load(
                std::memory_order_acquire) ||
            outputMergerDetourPatchesOwned();
        return callsitesOwned && outputMergerOwned &&
            pixelShaderResourceOwned && pixelShaderSamplerOwned &&
            pixelShaderCreationOwned && pixelShaderBindOwned &&
            drawIndexedOwned && drawOwned &&
            drawIndexedInstancedOwned && drawInstancedOwned;
    }

    ShadowResourceDiagnosticSnapshot
        shadowResourceDiagnosticSnapshot() noexcept
    {
        ShadowResourceDiagnosticSnapshot result;
        {
            std::scoped_lock lock(captureMutex);
            result.groupReadable = lastGroupObservation.readable;
            result.cascadeTransformContractVerified =
                cascadeTransformContractVerified.load(
                    std::memory_order_acquire);
            result.lastSourceIndex = lastSourceIndex;
            result.lastGroup = lastGroupObservation.group;
            result.lastCommandContext =
                lastGroupObservation.commandContext;
            result.lastEntries = lastGroupObservation.entries;
            result.lastCascadeMask = lastGroupObservation.cascadeMask;
            result.lastCascadeCount =
                lastGroupObservation.cascadeCount;
            result.cascades = lastGroupObservation.cascades;
            result.lastThreadedRenderer = lastThreadedRenderer;
            result.lastImmediateExecutionEligible =
                lastImmediateExecutionEligible;
            result.lastSecondaryCommandMode =
                lastSecondaryCommandMode;
            result.uniqueResources = static_cast<std::uint32_t>(
                retainedResourceCount);
            for (std::size_t index = 0;
                 index < retainedResourceCount;
                 ++index) {
                result.resources[index] =
                    retainedResources[index].observation;
            }
        }

        std::scoped_lock lock(lifecycleMutex);
        result.installed = installed.load(std::memory_order_acquire);
        for (std::size_t index = 0;
             index < callPatches.size();
             ++index) {
            result.callOwned[index] = callPatches[index].ownsCode();
        }
        result.captureRequested = captureRequested.load(
            std::memory_order_acquire);
        result.qualified = qualified.load(std::memory_order_acquire);
        result.timedOut = timedOut.load(std::memory_order_acquire);
        result.outputMergerDetourInstalled =
            outputMergerDetourInstalled.load(std::memory_order_acquire);
        result.outputMergerDetourOwned =
            !result.outputMergerDetourInstalled ||
            outputMergerDetourPatchesOwned();
        result.pixelShaderResourceDetourInstalled =
            pixelShaderResourceDetourInstalled.load(
                std::memory_order_acquire);
        result.pixelShaderResourceDetourOwned =
            !result.pixelShaderResourceDetourInstalled ||
            outputMergerDetourPatchesOwned();
        result.pixelShaderSamplerDetourInstalled =
            pixelShaderSamplerDetourInstalled.load(
                std::memory_order_acquire);
        result.pixelShaderSamplerDetourOwned =
            !result.pixelShaderSamplerDetourInstalled ||
            outputMergerDetourPatchesOwned();
        result.pixelShaderCreationDetourInstalled =
            pixelShaderCreationDetourInstalled.load(
                std::memory_order_acquire);
        result.pixelShaderCreationDetourOwned =
            !result.pixelShaderCreationDetourInstalled ||
            outputMergerDetourPatchesOwned();
        result.pixelShaderBindDetourInstalled =
            pixelShaderBindDetourInstalled.load(
                std::memory_order_acquire);
        result.pixelShaderBindDetourOwned =
            !result.pixelShaderBindDetourInstalled ||
            outputMergerDetourPatchesOwned();
        result.drawIndexedDetourInstalled =
            drawIndexedDetourInstalled.load(std::memory_order_acquire);
        result.drawIndexedDetourOwned =
            !result.drawIndexedDetourInstalled ||
            outputMergerDetourPatchesOwned();
        result.drawDetourInstalled =
            drawDetourInstalled.load(std::memory_order_acquire);
        result.drawDetourOwned =
            !result.drawDetourInstalled ||
            outputMergerDetourPatchesOwned();
        result.drawIndexedInstancedDetourInstalled =
            drawIndexedInstancedDetourInstalled.load(
                std::memory_order_acquire);
        result.drawIndexedInstancedDetourOwned =
            !result.drawIndexedInstancedDetourInstalled ||
            outputMergerDetourPatchesOwned();
        result.drawInstancedDetourInstalled =
            drawInstancedDetourInstalled.load(std::memory_order_acquire);
        result.drawInstancedDetourOwned =
            !result.drawInstancedDetourInstalled ||
            outputMergerDetourPatchesOwned();
        result.deferredContextCovered = deferredContextCovered;
        result.correlationRearmed = correlationRearmed.load(
            std::memory_order_acquire);
        result.outputMergerDetourCount = static_cast<std::uint32_t>(
            outputMergerDetourCount);
        result.pixelShaderResourceDetourCount =
            static_cast<std::uint32_t>(pixelShaderResourceDetourCount);
        result.pixelShaderSamplerDetourCount =
            static_cast<std::uint32_t>(pixelShaderSamplerDetourCount);
        result.pixelShaderBindDetourCount =
            static_cast<std::uint32_t>(pixelShaderBindDetourCount);
        result.drawIndexedDetourCount =
            static_cast<std::uint32_t>(drawIndexedDetourCount);
        result.drawDetourCount =
            static_cast<std::uint32_t>(drawDetourCount);
        result.drawIndexedInstancedDetourCount =
            static_cast<std::uint32_t>(drawIndexedInstancedDetourCount);
        result.drawInstancedDetourCount =
            static_cast<std::uint32_t>(drawInstancedDetourCount);
        result.pixelShaderCreationTarget =
            reinterpret_cast<std::uintptr_t>(
                pixelShaderCreationDetour.target);
        result.pixelShaderCreationPatch =
            reinterpret_cast<std::uintptr_t>(
                pixelShaderCreationDetour.patch.patchAddress);
        result.renderTarget = directionalShadowRenderTarget;
        for (std::size_t index = 0;
             index < outputMergerDetourCount;
             ++index) {
            result.outputMergerTargets[index] =
                reinterpret_cast<std::uintptr_t>(
                    outputMergerDetours[index].target);
            result.outputMergerPatches[index] =
                reinterpret_cast<std::uintptr_t>(
                    outputMergerDetours[index].patch.patchAddress);
        }
        for (std::size_t index = 0;
             index < pixelShaderResourceDetourCount;
             ++index) {
            result.pixelShaderResourceTargets[index] =
                reinterpret_cast<std::uintptr_t>(
                    pixelShaderResourceDetours[index].target);
            result.pixelShaderResourcePatches[index] =
                reinterpret_cast<std::uintptr_t>(
                    pixelShaderResourceDetours[index].patch.patchAddress);
        }
        for (std::size_t index = 0;
             index < pixelShaderSamplerDetourCount;
             ++index) {
            result.pixelShaderSamplerTargets[index] =
                reinterpret_cast<std::uintptr_t>(
                    pixelShaderSamplerDetours[index].target);
            result.pixelShaderSamplerPatches[index] =
                reinterpret_cast<std::uintptr_t>(
                    pixelShaderSamplerDetours[index].patch.patchAddress);
        }
        for (std::size_t index = 0;
             index < pixelShaderBindDetourCount;
             ++index) {
            result.pixelShaderBindTargets[index] =
                reinterpret_cast<std::uintptr_t>(
                    pixelShaderBindDetours[index].target);
            result.pixelShaderBindPatches[index] =
                reinterpret_cast<std::uintptr_t>(
                    pixelShaderBindDetours[index].patch.patchAddress);
        }
        for (std::size_t index = 0;
             index < drawIndexedDetourCount;
             ++index) {
            result.drawIndexedTargets[index] =
                reinterpret_cast<std::uintptr_t>(
                    drawIndexedDetours[index].target);
            result.drawIndexedPatches[index] =
                reinterpret_cast<std::uintptr_t>(
                    drawIndexedDetours[index].patch.patchAddress);
        }
        for (std::size_t index = 0;
             index < drawDetourCount;
             ++index) {
            result.drawTargets[index] = reinterpret_cast<std::uintptr_t>(
                drawDetours[index].target);
            result.drawPatches[index] =
                reinterpret_cast<std::uintptr_t>(
                    drawDetours[index].patch.patchAddress);
        }
        for (std::size_t index = 0;
             index < drawIndexedInstancedDetourCount;
             ++index) {
            result.drawIndexedInstancedTargets[index] =
                reinterpret_cast<std::uintptr_t>(
                    drawIndexedInstancedDetours[index].target);
            result.drawIndexedInstancedPatches[index] =
                reinterpret_cast<std::uintptr_t>(
                    drawIndexedInstancedDetours[index].patch.patchAddress);
        }
        for (std::size_t index = 0;
             index < drawInstancedDetourCount;
             ++index) {
            result.drawInstancedTargets[index] =
                reinterpret_cast<std::uintptr_t>(
                    drawInstancedDetours[index].target);
            result.drawInstancedPatches[index] =
                reinterpret_cast<std::uintptr_t>(
                    drawInstancedDetours[index].patch.patchAddress);
        }
        result.callsites = renderCallsites;
        result.hookInvocations = hookInvocations.load(
            std::memory_order_relaxed);
        result.captureAttempts = captureAttempts.load(
            std::memory_order_relaxed);
        result.successfulCaptures = successfulCaptures.load(
            std::memory_order_relaxed);
        result.scopedCaptures = scopedCaptures.load(
            std::memory_order_relaxed);
        result.contextTypeDispatchFallbacks =
            contextTypeDispatchFallbacks.load(std::memory_order_relaxed);
        result.captureWindowCount = captureWindowCount.load(
            std::memory_order_relaxed);
        result.schedulingPathMask = schedulingPathMask.load(
            std::memory_order_relaxed);
        result.executorObservationPathMask =
            executorObservationPathMask.load(
                std::memory_order_relaxed);
        result.postRenderCascadeProjectionCaptured =
            postRenderCascadeProjectionCaptured.load(
                std::memory_order_acquire);
        for (std::size_t index = 0;
             index < schedulingPathCounts.size();
             ++index) {
            result.schedulingPathCounts[index] =
                schedulingPathCounts[index].load(
                    std::memory_order_relaxed);
        }
        return result;
    }

    bool acquireDirectionalShadowFrame(
        DirectionalShadowFrame& output) noexcept
    {
        output = {};
        std::scoped_lock lock(captureMutex);
        if (!publishedDirectionalShadowFrame ||
            publishedDirectionalShadowFrame.producerSequence !=
                latestProducerSequence.load(std::memory_order_acquire)) {
            return false;
        }
        output = publishedDirectionalShadowFrame;
        return static_cast<bool>(output);
    }
}
