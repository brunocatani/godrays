#pragma once

#include <array>
#include <cstdint>

#include <d3d11.h>
#include <wrl/client.h>

namespace godrays::render
{
    inline constexpr std::size_t directionalShadowCallsiteCount = 3;
    inline constexpr std::size_t maximumDirectionalShadowCascades = 8;
    inline constexpr std::size_t maximumDirectionalShadowResources = 32;
    inline constexpr std::size_t outputMergerDetourCapacity = 2;
    inline constexpr std::size_t pixelShaderResourceDetourCapacity = 2;
    inline constexpr std::size_t pixelShaderSamplerDetourCapacity = 2;
    inline constexpr std::size_t pixelShaderBindDetourCapacity = 2;
    inline constexpr std::size_t drawIndexedDetourCapacity = 2;
    inline constexpr std::size_t drawDetourCapacity = 2;
    inline constexpr std::size_t drawIndexedInstancedDetourCapacity = 2;
    inline constexpr std::size_t drawInstancedDetourCapacity = 2;
    inline constexpr std::size_t directionalShadowSchedulingPathCount = 4;

    struct DirectionalShadowExecutorSnapshot
    {
        bool readable{};
        bool dispatchExecutable{};
        bool dispatchOwnedByExecutable{};
        std::uintptr_t object{};
        std::uintptr_t vtable{};
        std::uintptr_t dispatchTarget{};
    };

    struct DirectionalShadowCascadeSnapshot
    {
        bool active{};
        bool readable{};
        bool splitFinite{};
        bool lightSpaceBoundsFinite{};
        bool lightSpaceBoundsOrdered{};
        bool nativeProjectionFinite{};
        bool nativeProjectionPopulated{};
        bool projectionBuilderCaptured{};
        bool builderBasisFinite{};
        bool builderPositionFinite{};
        bool transformFinite{};
        bool positionFinite{};
        bool cropFinite{};
        bool transformedVectorsFinite{};
        std::uintptr_t camera{};
        float splitDistance{};
        std::array<float, 6> lightSpaceBounds{};
        std::array<float, 16> nativeProjection{};
        std::array<std::array<float, 3>, 3> builderBasis{};
        std::array<float, 3> builderPosition{};
        std::array<float, 12> lightTransform{};
        std::array<float, 3> lightPosition{};
        std::array<float, 4> cropLimits{};
        std::array<float, 4> transformedVector0{};
        std::array<float, 4> transformedVector1{};
        float texelScale{};
        std::int32_t quantizationDivisor{};
        std::array<std::int32_t, 4> quantizedBounds{};
        DirectionalShadowExecutorSnapshot primaryExecutor{};
        DirectionalShadowExecutorSnapshot secondaryExecutor{};
    };

    struct DirectionalShadowResourceSnapshot
    {
        bool observed{};
        bool shaderResourceBound{};
        bool shaderResourceViewCreated{};
        bool fullArrayShaderResourceViewCreated{};
        std::uint32_t captureClassMask{};
        std::uint32_t contextTypeMask{};
        std::uint32_t sourceMask{};
        std::uint32_t cascadeMask{};
        std::uint32_t observedArraySliceMask{};
        std::uint32_t renderTargetCount{};
        std::uint32_t firstCaptureWindow{};
        std::uintptr_t identity{};
        std::uint64_t observations{};
        std::uint64_t firstProducerSequence{};
        std::uint32_t width{};
        std::uint32_t height{};
        std::uint32_t textureFormat{};
        std::uint32_t bindFlags{};
        std::uint32_t sampleCount{};
        std::uint32_t textureArraySize{};
        std::uint32_t viewFormat{};
        std::uint32_t viewDimension{};
        std::uint32_t firstArraySlice{};
        std::uint32_t viewArraySize{};
        std::uint32_t shaderResourceFormat{};
        std::int32_t shaderResourceResult{};
        std::int32_t fullArrayShaderResourceResult{};
    };

    struct DirectionalShadowFrame final
    {
        bool valid{};
        std::uint64_t producerSequence{};
        std::uint64_t resourceCompletionOrder{};
        std::size_t resourceIndex{ static_cast<std::size_t>(-1) };
        std::uint32_t producerSourceIndex{};
        std::uint32_t cascadeMask{};
        std::uint32_t cascadeCount{};
        std::uint32_t width{};
        std::uint32_t height{};
        std::uint32_t arraySize{};
        std::uintptr_t producerGroup{};
        std::uintptr_t producerEntries{};
        std::uintptr_t resourceIdentity{};
        std::array<
            DirectionalShadowCascadeSnapshot,
            maximumDirectionalShadowCascades>
            cascades{};
        Microsoft::WRL::ComPtr<ID3D11ShaderResourceView> shadowView;

        [[nodiscard]] explicit operator bool() const noexcept
        {
            return valid && producerSequence != 0 && cascadeMask != 0 &&
                cascadeCount != 0 && width != 0 && height != 0 &&
                arraySize >= cascadeCount && shadowView;
        }
    };

    struct ShadowResourceDiagnosticSnapshot
    {
        bool installed{};
        std::array<bool, directionalShadowCallsiteCount> callOwned{};
        bool captureRequested{};
        bool qualified{};
        bool timedOut{};
        bool outputMergerDetourInstalled{};
        bool outputMergerDetourOwned{};
        bool pixelShaderResourceDetourInstalled{};
        bool pixelShaderResourceDetourOwned{};
        bool pixelShaderSamplerDetourInstalled{};
        bool pixelShaderSamplerDetourOwned{};
        bool pixelShaderCreationDetourInstalled{};
        bool pixelShaderCreationDetourOwned{};
        bool pixelShaderBindDetourInstalled{};
        bool pixelShaderBindDetourOwned{};
        bool drawIndexedDetourInstalled{};
        bool drawIndexedDetourOwned{};
        bool drawDetourInstalled{};
        bool drawDetourOwned{};
        bool drawIndexedInstancedDetourInstalled{};
        bool drawIndexedInstancedDetourOwned{};
        bool drawInstancedDetourInstalled{};
        bool drawInstancedDetourOwned{};
        bool deferredContextCovered{};
        bool correlationRearmed{};
        bool groupReadable{};
        bool cascadeTransformContractVerified{};
        std::uintptr_t renderTarget{};
        std::uint32_t outputMergerDetourCount{};
        std::uint32_t pixelShaderResourceDetourCount{};
        std::uint32_t pixelShaderSamplerDetourCount{};
        std::uint32_t pixelShaderBindDetourCount{};
        std::uint32_t drawIndexedDetourCount{};
        std::uint32_t drawDetourCount{};
        std::uint32_t drawIndexedInstancedDetourCount{};
        std::uint32_t drawInstancedDetourCount{};
        std::uintptr_t pixelShaderCreationTarget{};
        std::uintptr_t pixelShaderCreationPatch{};
        std::array<std::uintptr_t, outputMergerDetourCapacity>
            outputMergerTargets{};
        std::array<std::uintptr_t, outputMergerDetourCapacity>
            outputMergerPatches{};
        std::array<std::uintptr_t, pixelShaderResourceDetourCapacity>
            pixelShaderResourceTargets{};
        std::array<std::uintptr_t, pixelShaderResourceDetourCapacity>
            pixelShaderResourcePatches{};
        std::array<std::uintptr_t, pixelShaderSamplerDetourCapacity>
            pixelShaderSamplerTargets{};
        std::array<std::uintptr_t, pixelShaderSamplerDetourCapacity>
            pixelShaderSamplerPatches{};
        std::array<std::uintptr_t, pixelShaderBindDetourCapacity>
            pixelShaderBindTargets{};
        std::array<std::uintptr_t, pixelShaderBindDetourCapacity>
            pixelShaderBindPatches{};
        std::array<std::uintptr_t, drawIndexedDetourCapacity>
            drawIndexedTargets{};
        std::array<std::uintptr_t, drawIndexedDetourCapacity>
            drawIndexedPatches{};
        std::array<std::uintptr_t, drawDetourCapacity>
            drawTargets{};
        std::array<std::uintptr_t, drawDetourCapacity>
            drawPatches{};
        std::array<std::uintptr_t, drawIndexedInstancedDetourCapacity>
            drawIndexedInstancedTargets{};
        std::array<std::uintptr_t, drawIndexedInstancedDetourCapacity>
            drawIndexedInstancedPatches{};
        std::array<std::uintptr_t, drawInstancedDetourCapacity>
            drawInstancedTargets{};
        std::array<std::uintptr_t, drawInstancedDetourCapacity>
            drawInstancedPatches{};
        std::array<std::uintptr_t, directionalShadowCallsiteCount>
            callsites{};
        std::uint64_t hookInvocations{};
        std::uint64_t captureAttempts{};
        std::uint64_t successfulCaptures{};
        std::uint64_t scopedCaptures{};
        std::uint64_t contextTypeDispatchFallbacks{};
        std::uint32_t captureWindowCount{};
        std::uint32_t uniqueResources{};
        std::uint32_t schedulingPathMask{};
        std::uint32_t executorObservationPathMask{};
        bool postRenderCascadeProjectionCaptured{};
        std::array<
            std::uint64_t,
            directionalShadowSchedulingPathCount>
            schedulingPathCounts{};
        bool lastThreadedRenderer{};
        bool lastImmediateExecutionEligible{};
        std::uint8_t lastSecondaryCommandMode{};
        std::uint32_t lastSourceIndex{};
        std::uintptr_t lastCommandContext{};
        std::uintptr_t lastGroup{};
        std::uintptr_t lastEntries{};
        std::uint32_t lastCascadeMask{};
        std::uint32_t lastCascadeCount{};
        std::array<
            DirectionalShadowCascadeSnapshot,
            maximumDirectionalShadowCascades>
            cascades{};
        std::array<
            DirectionalShadowResourceSnapshot,
            maximumDirectionalShadowResources>
            resources{};
    };

    class ScopedShadowResourceObservationSuppression final
    {
    public:
        ScopedShadowResourceObservationSuppression() noexcept;
        ~ScopedShadowResourceObservationSuppression() noexcept;

        ScopedShadowResourceObservationSuppression(
            const ScopedShadowResourceObservationSuppression&) = delete;
        ScopedShadowResourceObservationSuppression& operator=(
            const ScopedShadowResourceObservationSuppression&) = delete;

    private:
        bool previous_{};
    };

    [[nodiscard]] bool installShadowResourceDiagnostic() noexcept;
    [[nodiscard]] bool prepareShadowResourceDiagnostic() noexcept;
    [[nodiscard]] bool ownsShadowResourceDiagnosticHooks() noexcept;
    [[nodiscard]] ShadowResourceDiagnosticSnapshot
        shadowResourceDiagnosticSnapshot() noexcept;
    [[nodiscard]] bool acquireDirectionalShadowFrame(
        DirectionalShadowFrame& output) noexcept;
}
