#pragma once

#include <array>
#include <cstddef>
#include <cstdint>

#include <wrl/client.h>

#include "render/StereoCamera.h"

struct ID3D11ShaderResourceView;
struct ID3D11DeviceContext;
struct ID3D11Buffer;
struct ID3D11PixelShader;
struct ID3D11SamplerState;

namespace godrays::render
{
    enum class DFLightDrawMethod : std::uint32_t
    {
        drawIndexed = 1,
        draw = 2,
        drawIndexedInstanced = 3,
        drawInstanced = 4
    };

    struct GfsdkDirectionalPassAssembly;
    struct GfsdkLightDescAssembly;
    struct GfsdkViewerDescPair;

    inline constexpr std::size_t dFLightEyeCount = 2;
    inline constexpr std::size_t dFLightCascadeCount = 4;
    inline constexpr std::size_t dFLightMatrixRowCount = 3;
    inline constexpr std::size_t dFLightMatrixColumnCount = 4;

    using DFLightMatrixRow =
        std::array<float, dFLightMatrixColumnCount>;
    using DFLightCascadeMatrix =
        std::array<DFLightMatrixRow, dFLightMatrixRowCount>;
    using DFLightEyeMatrices =
        std::array<DFLightCascadeMatrix, dFLightCascadeCount>;
    using DFLightEyeOrigin = std::array<float, 4>;

    struct DFLightInlineProducerSnapshot
    {
        bool valid{};
        std::uintptr_t viewProvider{};
        std::uintptr_t viewTransformDispatch{};
        std::array<float, 16> baseTransform{};
        std::array<std::array<float, 3>, dFLightEyeCount> sourceVectors{};
    };

    struct DFLightDepthBindingSnapshot
    {
        bool stable{};
        bool callOwned{};
        bool identityVerified{};
        std::uint64_t callInvocations{};
        std::uint64_t captureAttempts{};
        std::uint64_t successfulCaptures{};
        std::uint64_t rejectedCaptures{};
        bool firstReportQueued{};
        bool firstReportCompleted{};
        std::uint64_t firstReportQueueFailures{};
        std::uint32_t failureStage{};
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
        bool textureContractValid{};
        std::size_t qualifiedResourceIndex{ static_cast<std::size_t>(-1) };
    };

    struct DFLightShadowProjectionSnapshot
    {
        bool stable{};
        bool originValid{};
        bool nativeViewportValid{};
        bool nativeShadowFilterValid{};
        std::uint64_t captureId{};
        std::size_t qualifiedShadowResourceIndex{
            static_cast<std::size_t>(-1)
        };
        std::uint32_t descriptor{};
        std::uint32_t matrixFiniteMask{};
        std::uint32_t matrixNonZeroMask{};
        std::array<float, 2> viewportScale{};
        std::array<float, 2> depthUvScale{};
        std::array<float, 2> cascadeBlendDepth{};
        float shadowTexelScale{};
        std::array<std::array<float, 2>, 2> cascadeDepthRange{};
        StereoCameraSnapshot reconstructionCamera{};
        DFLightInlineProducerSnapshot producer{};
        std::array<DFLightEyeOrigin, dFLightEyeCount> origin{};
        std::array<DFLightEyeMatrices, dFLightEyeCount> matrices{};
    };

    struct DFLightGpuBindingSnapshot
    {
        struct DirectionalLightConstants
        {
            bool copyIssued{};
            bool complete{};
            bool failed{};
            bool valid{};
            std::uint64_t attempts{};
            std::uint64_t pendingMaps{};
            std::uint32_t result{};
            std::array<float, 4> viewportScale{};
            std::array<std::array<float, 4>, dFLightEyeCount> direction{};
            std::array<float, 4> color{};
            std::array<float, dFLightEyeCount> directionNorm{};
            float eyeDirectionDifference{};
        };

        bool stable{};
        std::uint64_t bindingId{};
        std::uint64_t observations{};
        std::uint64_t qualifiedPairs{};
        std::uint64_t contendedPublications{};
        std::uint64_t shaderCreationObservations{};
        std::uint64_t verifiedShaderCreations{};
        std::uint64_t shaderBindingObservations{};
        std::uint64_t verifiedShaderBindings{};
        std::uintptr_t context{};
        std::uintptr_t pixelShader{};
        std::size_t pixelShaderRegistryIndex{
            static_cast<std::size_t>(-1)
        };
        std::size_t pixelShaderBytecodeLength{};
        std::array<std::uint32_t, 4> pixelShaderChecksumWords{};
        bool pixelShaderVerified{};
        std::uintptr_t depthView{};
        std::uintptr_t shadowView{};
        std::uintptr_t comparisonSampler{};
        std::uintptr_t nativeDFLightConstantBuffer{};
        std::uintptr_t nativeStereoConstantBuffer{};
        std::uintptr_t nativeCameraConstantBuffer{};
        bool constantSnapshotsReady{};
        std::uint64_t constantSnapshotBindingId{};
        std::uint64_t constantSnapshotCopies{};
        std::uint64_t constantSnapshotFailures{};
        std::uint64_t constantSnapshotContentions{};
        std::uintptr_t dFLightConstantSnapshot{};
        std::uintptr_t stereoConstantSnapshot{};
        std::uintptr_t cameraConstantSnapshot{};
        std::size_t qualifiedDepthResourceIndex{
            static_cast<std::size_t>(-1)
        };
        std::size_t qualifiedShadowResourceIndex{
            static_cast<std::size_t>(-1)
        };
        std::size_t qualifiedComparisonSamplerIndex{
            static_cast<std::size_t>(-1)
        };
        std::size_t qualifiedNativeDFLightConstantBufferIndex{
            static_cast<std::size_t>(-1)
        };
        std::size_t qualifiedNativeStereoConstantBufferIndex{
            static_cast<std::size_t>(-1)
        };
        std::size_t qualifiedNativeCameraConstantBufferIndex{
            static_cast<std::size_t>(-1)
        };
        std::uint32_t nativeDFLightConstantBufferBytes{};
        std::uint32_t nativeStereoConstantBufferBytes{};
        std::uint32_t nativeCameraConstantBufferBytes{};
        std::uint32_t comparisonSamplerFilter{};
        std::uint32_t comparisonSamplerAddressU{};
        std::uint32_t comparisonSamplerAddressV{};
        std::uint32_t comparisonSamplerAddressW{};
        std::uint32_t comparisonFunction{};
        DirectionalLightConstants directionalLightConstants{};
    };

    struct DFLightPacketShadowBindingSnapshot
    {
        bool stable{};
        std::uint64_t bindingId{};
        std::uintptr_t context{};
        std::uintptr_t shadowView{};
        std::uintptr_t comparisonSampler{};
        std::size_t qualifiedShadowResourceIndex{
            static_cast<std::size_t>(-1)
        };
        std::size_t qualifiedComparisonSamplerIndex{
            static_cast<std::size_t>(-1)
        };
        std::uint32_t comparisonSamplerFilter{};
        std::uint32_t comparisonSamplerAddressU{};
        std::uint32_t comparisonSamplerAddressV{};
        std::uint32_t comparisonSamplerAddressW{};
        std::uint32_t comparisonFunction{};
    };

    struct DFLightShadowDiagnosticSnapshot
    {
        bool installed{};
        bool vtableOwned{};
        bool techniqueVtableOwned{};
        bool bindingCallOwned{};
        bool depthBindingCallOwned{};
        bool identityVerified{};
        bool bindingIdentityVerified{};
        bool depthBindingIdentityVerified{};
        bool protectionRestored{};
        bool captureStable{};
        std::uint64_t invocations{};
        std::uint64_t directionalInvocations{};
        std::uint64_t successfulCaptures{};
        std::uint64_t rejectedCaptures{};
        std::uint64_t resourcePairingFailures{};
        std::uint64_t contendedCaptures{};
        bool firstCaptureReportQueued{};
        bool firstCaptureReportCompleted{};
        std::uint64_t firstCaptureReportQueueFailures{};
        std::uint32_t lastDescriptor{};
        std::uint8_t splitBlendLocation{ 0xFF };
        std::uint8_t splitDistanceLocation{ 0xFF };
        std::uint8_t matrixLocation{ 0xFF };
        std::uint8_t projectionLocation{ 0xFF };
        std::uint8_t shadowFilterLocation{ 0xFF };
        std::uint8_t viewportScaleLocation{ 0xFF };
        std::uint8_t depthUvScaleLocation{ 0xFF };
        std::uintptr_t metadata{};
        std::uintptr_t constantGroup{};
        std::uintptr_t staging{};
        bool splitBlendValid{};
        bool splitDistancesValid{};
        bool projectionValid{};
        bool shadowFilterValid{};
        bool viewportScaleValid{};
        bool depthUvScaleValid{};
        bool originValid{};
        std::array<float, 4> splitBlend{};
        std::array<float, 4> splitDistances{};
        std::array<float, 8> projection{};
        std::array<float, 4> shadowFilter{};
        std::array<float, 2> viewportScale{};
        std::array<float, 2> depthUvScale{};
        DFLightInlineProducerSnapshot producer{};
        std::array<DFLightEyeOrigin, dFLightEyeCount> origin{};
        std::array<DFLightEyeMatrices, dFLightEyeCount> matrices{};
        std::array<bool, dFLightEyeCount * dFLightCascadeCount>
            matrixFinite{};
        std::array<bool, dFLightEyeCount * dFLightCascadeCount>
            matrixNonZero{};
        bool bindingCaptureStable{};
        std::uint64_t bindingCallInvocations{};
        std::uint64_t bindingCaptureAttempts{};
        std::uint64_t successfulBindingCaptures{};
        std::uint64_t rejectedBindingCaptures{};
        bool firstBindingReportQueued{};
        bool firstBindingReportCompleted{};
        std::uint64_t firstBindingReportQueueFailures{};
        std::uint32_t bindingFailureStage{};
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
        std::size_t qualifiedResourceIndex{ static_cast<std::size_t>(-1) };
        bool resourceCensusMatched{};
        std::uint32_t resourceCensusIndex{ static_cast<std::uint32_t>(-1) };
        DFLightGpuBindingSnapshot gpuBinding{};
        DFLightDepthBindingSnapshot nativeDepth{};
    };

    [[nodiscard]] bool installDFLightShadowDiagnostic() noexcept;
    [[nodiscard]] bool ownsDFLightShadowDiagnosticHook() noexcept;
    [[nodiscard]] DFLightShadowDiagnosticSnapshot
        dFLightShadowDiagnosticSnapshot() noexcept;
    [[nodiscard]] bool acquireQualifiedDFLightShadowResource(
        std::size_t resourceIndex,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output) noexcept;
    [[nodiscard]] bool acquireQualifiedDFLightDepthResource(
        std::size_t resourceIndex,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output) noexcept;
    void observeDFLightPixelShaderResourceBinding(
        ID3D11DeviceContext* context,
        std::uint32_t startSlot,
        std::uint32_t viewCount,
        ID3D11ShaderResourceView* const* views) noexcept;
    void observeDFLightPixelShaderSamplerBinding(
        ID3D11DeviceContext* context,
        std::uint32_t startSlot,
        std::uint32_t samplerCount,
        ID3D11SamplerState* const* samplers) noexcept;
    void observeDFLightPixelShaderCreated(
        const void* bytecode,
        std::size_t bytecodeLength,
        ID3D11PixelShader* shader) noexcept;
    void observeDFLightPixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept;
    void observeDFLightDrawCompletion(
        ID3D11DeviceContext* context,
        DFLightDrawMethod method) noexcept;
    [[nodiscard]] bool acquireDFLightGpuBoundShadowResource(
        DFLightGpuBindingSnapshot& binding,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output,
        Microsoft::WRL::ComPtr<ID3D11SamplerState>& comparisonSampler,
        Microsoft::WRL::ComPtr<ID3D11Buffer>& nativeDFLightConstantBuffer,
        Microsoft::WRL::ComPtr<ID3D11Buffer>& nativeStereoConstantBuffer,
        Microsoft::WRL::ComPtr<ID3D11Buffer>& nativeCameraConstantBuffer) noexcept;
    [[nodiscard]] bool acquireDFLightPacketShadowBinding(
        DFLightPacketShadowBindingSnapshot& binding,
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView>& output,
        Microsoft::WRL::ComPtr<ID3D11SamplerState>& comparisonSampler)
        noexcept;
    [[nodiscard]] bool acquireDFLightShadowProjection(
        DFLightShadowProjectionSnapshot& output) noexcept;
    void stageGfsdkDirectionalPassInputs(
        const GfsdkViewerDescPair& viewers,
        bool godraysDataValid,
        float intensity) noexcept;
    [[nodiscard]] bool acquireGfsdkDirectionalProbeInputs(
        GfsdkLightDescAssembly& light,
        GfsdkDirectionalPassAssembly& pass) noexcept;
    [[nodiscard]] bool acquireGfsdkDirectionalFrameInputs(
        const GfsdkViewerDescPair& viewers,
        bool godraysDataValid,
        float intensity,
        GfsdkLightDescAssembly& light,
        GfsdkDirectionalPassAssembly& pass) noexcept;
    void logDFLightShadowDiagnosticSnapshot(const char* trigger) noexcept;
}
