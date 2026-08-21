#pragma once

#include "render/GfsdkApi.h"

#include <array>
#include <cstdint>
#include <limits>

struct ID3D11Device;
struct ID3D11DeviceContext;
struct ID3D11PixelShader;
struct ID3D11ShaderResourceView;
struct ID3D11Texture2D;

namespace godrays::render
{
    struct GfsdkMediumDescAssembly;
    struct GfsdkDirectionalPassAssembly;
    struct GfsdkLightDescAssembly;
    struct GfsdkShadowMapDescAssembly;
    struct GfsdkViewerDescPair;

    inline constexpr std::int32_t gfsdkProbeCallNotIssued =
        (std::numeric_limits<std::int32_t>::min)();

    enum class GfsdkResourceProbeStatus : std::uint32_t
    {
        notPrepared,
        inputsUnavailable,
        deviceUnavailable,
        libraryUnavailable,
        firstOpenFailed,
        secondOpenFailed,
        contextsAliased,
        resourceCreationFailed,
        stateIsolationUnavailable,
        prepared,
        waitingForVolumeInputs,
        waitingForSceneInputs,
        sceneColorInvalid,
        sceneDepthInvalid,
        firstBeginFailed,
        firstDepthFailed,
        firstVolumeFailed,
        firstEndFailed,
        firstApplyFailed,
        secondBeginFailed,
        secondDepthFailed,
        secondVolumeFailed,
        secondEndFailed,
        secondApplyFailed,
        internalDepthInvalid,
        internalDepthAliased,
        closeFailed,
        readbackPending,
        firstReadbackFailed,
        secondReadbackFailed,
        firstInputReadbackFailed,
        secondInputReadbackFailed,
        readbackTimedOut,
        firstOutputEmpty,
        secondOutputEmpty,
        firstOutputUnchanged,
        secondOutputUnchanged,
        outputSamplesIdentical,
        succeeded
    };

    struct GfsdkResourceProbeEyeSnapshot
    {
        std::int32_t beginStatus{ gfsdkProbeCallNotIssued };
        std::int32_t getDepthStatus{ gfsdkProbeCallNotIssued };
        std::int32_t renderVolumeStatus{ gfsdkProbeCallNotIssued };
        std::int32_t endStatus{ gfsdkProbeCallNotIssued };
        std::int32_t applyLightingStatus{ gfsdkProbeCallNotIssued };
        std::uintptr_t context{};
        std::uintptr_t internalDepthView{};
        std::uintptr_t internalDepthResource{};
        std::uint32_t viewerWidth{};
        std::uint32_t viewerHeight{};
        std::uint32_t depthViewFormat{};
        std::uint32_t depthViewDimension{};
        std::uint32_t textureWidth{};
        std::uint32_t textureHeight{};
        std::uint32_t textureMipLevels{};
        std::uint32_t textureArraySize{};
        std::uint32_t textureFormat{};
        std::uint32_t textureBindFlags{};
        std::uint32_t textureSampleCount{};
        std::int32_t readbackMapStatus{ gfsdkProbeCallNotIssued };
        std::int32_t inputReadbackMapStatus{ gfsdkProbeCallNotIssued };
        std::uint32_t sampledPixels{};
        std::uint32_t nonZeroSamples{};
        std::uint32_t nonBlackSamples{};
        std::uint64_t sampleHash{};
        std::uint64_t inputSampleHash{};
        std::uint32_t changedSamples{};
        float maximumInputOutputChannelDelta{};
        float meanAbsoluteInputOutputDelta{};
        std::array<float, 3> minimumChannels{};
        std::array<float, 3> maximumChannels{};
        std::array<float, 3> meanChannels{};
        bool internalDepthValid{};
    };

    struct GfsdkSceneTargetSnapshot
    {
        bool captured{};
        bool readbackCompleted{};
        std::int32_t resourceCreationResult{ gfsdkProbeCallNotIssued };
        std::int32_t readbackMapStatus{ gfsdkProbeCallNotIssued };
        std::uintptr_t context{};
        std::uintptr_t renderTargetView{};
        std::uintptr_t resource{};
        std::uint32_t renderTargetIndex{};
        std::uint32_t viewFormat{};
        std::uint32_t viewDimension{};
        std::uint32_t textureWidth{};
        std::uint32_t textureHeight{};
        std::uint32_t textureMipLevels{};
        std::uint32_t textureArraySize{};
        std::uint32_t textureFormat{};
        std::uint32_t textureBindFlags{};
        std::uint32_t textureSampleCount{};
        std::uint32_t bytesPerPixel{};
        std::uint32_t sampledPixels{};
        std::uint32_t nonZeroSamples{};
        std::uint32_t nonBlackSamples{};
        std::uint64_t sampleHash{};
        std::array<std::uint8_t, 4> minimumChannels{};
        std::array<std::uint8_t, 4> maximumChannels{};
        std::array<float, 4> meanChannels{};
    };

    struct GfsdkResourceProbeSnapshot
    {
        bool staged{};
        bool prepared{};
        bool attempted{};
        bool completed{};
        bool succeeded{};
        bool volumeStaged{};
        bool reportQueued{};
        bool reportCompleted{};
        std::uint64_t reportQueueFailures{};
        GfsdkResourceProbeStatus status{
            GfsdkResourceProbeStatus::notPrepared
        };
        GfsdkLibraryStatus libraryStatus{ GfsdkLibraryStatus::notLoaded };
        std::uint32_t libraryVersion{};
        std::int32_t libraryVersionStatus{};
        std::uint32_t libraryWin32Error{};
        std::int32_t resourceCreationResult{};
        std::int32_t stateIsolationResult{};
        bool stateIsolationReady{};
        std::uintptr_t shadowSource{};
        float volumeBlendFactor{};
        float targetRaySize{};
        std::uint32_t gridResolution{};
        float shadowBias{};
        std::uint32_t upsampleQuality{};
        float applyBlendFactor{};
        bool sceneInputsCopied{};
        bool dflightSceneCaptureAttempted{};
        bool dflightSceneCaptureIssued{};
        bool dflightSceneCaptureCompleted{};
        std::uint32_t dflightSceneCaptureAttempts{};
        std::uint64_t dflightSceneDrawCompletions{};
        std::uint32_t dflightSceneDrawMethod{};
        std::uint32_t dflightSceneTargetCount{};
        std::uint64_t sceneDepthFrameEpoch{};
        std::uint32_t sceneColorWidth{};
        std::uint32_t sceneColorHeight{};
        std::uint32_t sceneColorFormat{};
        std::uint32_t sceneDepthWidth{};
        std::uint32_t sceneDepthHeight{};
        std::uint32_t sceneDepthFormat{};
        bool readbackIssued{};
        bool readbackCompleted{};
        std::uint32_t readbackAttempts{};
        std::uint32_t differingSamples{};
        float maximumChannelDelta{};
        bool visibleReady{};
        bool visibleComposed{};
        bool visibleTerminal{};
        bool visibleReportQueued{};
        bool visibleReportCompleted{};
        std::uint64_t visibleAttempts{};
        std::uint64_t visibleFrames{};
        std::uint64_t visibleInputRejects{};
        std::uint32_t visibleLastInputRejectMask{};
        std::uint32_t visibleLastViewerStatus{};
        std::uint32_t visibleLastMediumStatus{};
        std::uint32_t visibleLastLightStatus{};
        std::uint32_t visibleLastPassStatus{};
        std::uint32_t visibleLastPerEyeWidth{};
        std::uint32_t visibleLastPerEyeHeight{};
        std::uint64_t visibleFailures{};
        std::uint64_t visibleReportQueueFailures{};
        std::uint64_t visibleOwnershipChecks{};
        std::uint64_t visibleOwnershipMatches{};
        std::uint64_t visibleOwnershipEpochMismatches{};
        std::uint64_t visibleOwnershipInputsUnavailable{};
        std::uint64_t visibleOwnershipInputMismatches{};
        std::uintptr_t visibleOwnershipExpectedInput{};
        std::uintptr_t visibleOwnershipActualInput{};
        std::uint64_t visibleOutputBindingAttempts{};
        std::uint64_t visibleOutputBindings{};
        std::uint64_t visibleOutputBindingFailures{};
        std::array<std::int32_t, 2> openStatus{
            gfsdkProbeCallNotIssued,
            gfsdkProbeCallNotIssued
        };
        std::array<std::int32_t, 2> closeStatus{
            gfsdkProbeCallNotIssued,
            gfsdkProbeCallNotIssued
        };
        std::array<GfsdkResourceProbeEyeSnapshot, 2> eyes{};
        std::array<GfsdkSceneTargetSnapshot, 2> dflightSceneTargets{};
    };

    void stageGfsdkResourceProbe(
        const GfsdkViewerDescPair& viewers,
        const GfsdkMediumDescAssembly& medium) noexcept;
    void stageGfsdkVolumeProbe(
        const GfsdkShadowMapDescAssembly& shadowMap,
        ID3D11ShaderResourceView* shadowSource,
        const GfsdkLightDescAssembly& light,
        const GfsdkDirectionalPassAssembly& pass) noexcept;
    [[nodiscard]] bool prepareGfsdkResourceProbe(
        ID3D11Device* device) noexcept;
    [[nodiscard]] bool gfsdkResourceProbeSceneInputArmed() noexcept;
    [[nodiscard]] bool gfsdkResourceProbeOwnsVisibleFrame(
        ID3D11DeviceContext* context,
        std::uint64_t frameEpoch) noexcept;
    void observeGfsdkVisibleOutputPixelShaderBinding(
        ID3D11DeviceContext* context,
        ID3D11PixelShader* shader) noexcept;
    class ScopedGfsdkVisibleOutputBinding final
    {
    public:
        explicit ScopedGfsdkVisibleOutputBinding(
            ID3D11DeviceContext* context) noexcept;
        ~ScopedGfsdkVisibleOutputBinding() noexcept;

        ScopedGfsdkVisibleOutputBinding(
            const ScopedGfsdkVisibleOutputBinding&) = delete;
        ScopedGfsdkVisibleOutputBinding& operator=(
            const ScopedGfsdkVisibleOutputBinding&) = delete;

    private:
        ID3D11DeviceContext* context_{};
        std::array<ID3D11ShaderResourceView*, 4> previousViews_{};
        bool active_{};
    };
    void observeGfsdkDFLightDrawCompletion(
        ID3D11DeviceContext* context,
        std::uint32_t drawMethod) noexcept;
    [[nodiscard]] bool runGfsdkResourceProbeOnRendererThread(
        ID3D11DeviceContext* context,
        ID3D11Texture2D* submittedColor,
        ID3D11ShaderResourceView* submittedDepth,
        std::uint64_t sceneDepthFrameEpoch,
        const GfsdkViewerDescPair& viewers,
        const GfsdkMediumDescAssembly& medium,
        const GfsdkLightDescAssembly& light,
        const GfsdkDirectionalPassAssembly& pass) noexcept;
    [[nodiscard]] GfsdkResourceProbeSnapshot
        gfsdkResourceProbeSnapshot() noexcept;
    [[nodiscard]] const char* gfsdkResourceProbeStatusName(
        GfsdkResourceProbeStatus status) noexcept;
}
