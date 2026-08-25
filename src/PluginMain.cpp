#include "PCH.h"

#include "Version.h"
#include "render/D3D11Bootstrap.h"
#include "render/DepthResourceDiagnostic.h"
#include "render/DFCompositeSceneProbe.h"
#include "render/DFLightShadowDiagnostic.h"
#include "render/GfsdkDescriptors.h"
#include "render/GfsdkLateComposite.h"
#include "render/GfsdkResourceProbe.h"
#include "render/GodraysDataDiagnostic.h"
#include "render/GfsdkContextProbe.h"
#include "render/ShadowResourceDiagnostic.h"
#include "render/SunbeamsStereoFix.h"
#include "render/SunbeamsOwnedRenderer.h"
#include "render/SunbeamsWorldFix.h"
#include "render/StereoCamera.h"
#include "render/StereoDiagnosticCompositor.h"
#include "render/StereoSubmission.h"
#include "runtime/SunbeamsAvailabilityGate.h"
#include "runtime/NativeFogOwnership.h"
#include "support/Logger.h"

extern "C" __declspec(dllexport) constinit F4SE::PluginVersionData F4SEPlugin_Version = []() noexcept {
    F4SE::PluginVersionData value{};
    value.PluginName("FO4VR Godrays");
    value.PluginVersion(REL::Version(
        godrays::version::major,
        godrays::version::minor,
        godrays::version::patch));
    value.AuthorName("PROJECT_ROCK_V2");
    return value;
}();

namespace
{
    // The retained world-volume pass owns the visible Godrays. Leave the
    // renderer-tail callsite completely engine-owned in this controlled
    // candidate; a dormant hook body is not enough to exclude the wrapper.
    constexpr bool gfsdkLateCompositeEnabledForCurrentRuntime = false;

    void reportPluginBoundaryFailure(
        const char* boundary,
        const char* detail) noexcept
    {
        char message[1024]{};
        std::snprintf(
            message,
            sizeof(message),
            "FO4VR Godrays: unhandled exception in %s%s%s\n",
            boundary ? boundary : "plugin boundary",
            detail ? ": " : "",
            detail ? detail : "");
        OutputDebugStringA(message);
        godrays::logging::critical("{}", message);
    }

    void logRendererSnapshot(const char* trigger) noexcept
    {
        const auto sunbeams =
            godrays::runtime::sunbeamsAvailabilitySnapshot();
        const auto nativeFog =
            godrays::runtime::nativeFogOwnershipSnapshot();
        const auto bootstrap = godrays::render::d3d11BootstrapSnapshot();
        const auto submission =
            godrays::render::stereoSubmissionSnapshot();
        const auto diagnostic =
            godrays::render::stereoDiagnosticSnapshot();
        const auto depth =
            godrays::render::depthResourceDiagnosticSnapshot();
        const auto shadow =
            godrays::render::shadowResourceDiagnosticSnapshot();
        const auto sunbeamsStereo =
            godrays::render::sunbeamsStereoFixSnapshot();
        const auto sunbeamsWorld =
            godrays::render::sunbeamsWorldFixSnapshot();
        const auto dFLight =
            godrays::render::dFLightShadowDiagnosticSnapshot();
        const auto camera =
            godrays::render::captureStereoCameraSnapshot();
        const auto godraysData =
            godrays::render::captureGodraysDataSnapshot();
        const auto gfsdkProbe =
            godrays::render::gfsdkContextProbeSnapshot();
        const auto viewerDescriptors =
            godrays::render::assembleGfsdkViewerDescs(
                camera,
                bootstrap.renderWidth,
                bootstrap.renderHeight,
                submission.submittedTargetWidth,
                submission.submittedTargetHeight);
        const auto mediumDescriptor =
            godrays::render::assembleGfsdkMediumDesc(godraysData);
        if constexpr (gfsdkLateCompositeEnabledForCurrentRuntime) {
            (void)godrays::render::prepareGfsdkLateComposite(
                godrays::render::capturedD3D11Device());
        }
        const auto gfsdkResourceProbe =
            godrays::render::gfsdkResourceProbeSnapshot();
        const auto gfsdkLateComposite =
            godrays::render::gfsdkLateCompositeSnapshot();
        const auto dfCompositeScene =
            godrays::render::dfCompositeSceneProbeSnapshot();
        godrays::logging::info(
            "Godrays host snapshot [{}]: started={}, contract={}, configResolved={}, requested={}, settingRecord={}, availability={}, applications={}, reloads=[accepted={},rejected={}].",
            trigger ? trigger : "unknown",
            sunbeams.started,
            sunbeams.contractValid,
            sunbeams.configResolved,
            sunbeams.godraysRequested,
            sunbeams.settingValue,
            sunbeams.availabilityValue,
            sunbeams.applications,
            sunbeams.acceptedReloads,
            sunbeams.rejectedReloads);
        godrays::logging::info(
            "Native fog ownership snapshot [{}]: started={}, customAtmosphere={}, original={}, current={}, applications={}.",
            trigger ? trigger : "unknown",
            nativeFog.started,
            nativeFog.customAtmosphereEnabled,
            nativeFog.originalFogEnabled,
            nativeFog.currentFogEnabled,
            nativeFog.applications);
        godrays::logging::info(
            "Retained Sunbeams stereo snapshot [{}]: prepared={}, ready={}, enabled={}, compile=0x{:08X}, replacementBytes={}, stockMatches={}, attempts={}, creations={}, failures={}, stockFallbacks={}, fallbackFailures={}.",
            trigger ? trigger : "unknown",
            sunbeamsStereo.preparationAttempted,
            sunbeamsStereo.replacementReady,
            sunbeamsStereo.replacementEnabled,
            static_cast<std::uint32_t>(sunbeamsStereo.compileResult),
            sunbeamsStereo.replacementBytecodeLength,
            sunbeamsStereo.stockMatches,
            sunbeamsStereo.replacementAttempts,
            sunbeamsStereo.replacementCreations,
            sunbeamsStereo.replacementCreationFailures,
            sunbeamsStereo.stockFallbacks,
            sunbeamsStereo.stockFallbackFailures);
        godrays::logging::info(
            "Retained Sunbeams world snapshot [{}]: installed={}, owned={}, sourceValid={}, projectionValid={}, invocations={}, overrides={}, rejected=[source={},projection={}], rear=[facing={},directional={},frames={},lineValid={},line=[{},{}]], rearReport=[queued={},completed={},failures={}], world=[{},{},{}], center=[{},{},{}], direction=[{},{},{}], projectiveW=[shared={},eyes=[{},{}]], negativeW=[{},{}], frontEyeUv=[[{},{}],[{},{}]], sunParams=[{},{}].",
            trigger ? trigger : "unknown",
            sunbeamsWorld.installed,
            sunbeamsWorld.branchOwned,
            sunbeamsWorld.sourceValid,
            sunbeamsWorld.projectionValid,
            sunbeamsWorld.invocations,
            sunbeamsWorld.overrides,
            sunbeamsWorld.rejectedSources,
            sunbeamsWorld.rejectedProjections,
            sunbeamsWorld.rearFacing,
            sunbeamsWorld.directionalSampling,
            sunbeamsWorld.rearFrameStreak,
            sunbeamsWorld.lineReferenceValid,
            sunbeamsWorld.stableLineDirection[0],
            sunbeamsWorld.stableLineDirection[1],
            sunbeamsWorld.sustainedRearReportQueued,
            sunbeamsWorld.sustainedRearReportCompleted,
            sunbeamsWorld.sustainedRearReportQueueFailures,
            sunbeamsWorld.sourceWorldPosition[0],
            sunbeamsWorld.sourceWorldPosition[1],
            sunbeamsWorld.sourceWorldPosition[2],
            sunbeamsWorld.stereoCenterOrigin[0],
            sunbeamsWorld.stereoCenterOrigin[1],
            sunbeamsWorld.stereoCenterOrigin[2],
            sunbeamsWorld.sourceWorldDirection[0],
            sunbeamsWorld.sourceWorldDirection[1],
            sunbeamsWorld.sourceWorldDirection[2],
            sunbeamsWorld.sharedProjectiveW,
            sunbeamsWorld.eyeProjectiveW[0],
            sunbeamsWorld.eyeProjectiveW[1],
            sunbeamsWorld.negativeProjectiveW[0],
            sunbeamsWorld.negativeProjectiveW[1],
            sunbeamsWorld.frontEyeLocalUv[0][0],
            sunbeamsWorld.frontEyeLocalUv[0][1],
            sunbeamsWorld.frontEyeLocalUv[1][0],
            sunbeamsWorld.frontEyeLocalUv[1][1],
            sunbeamsWorld.publishedSunParams[0],
            sunbeamsWorld.publishedSunParams[1]);
        godrays::logging::info(
            "D3D11 snapshot [{}]: importInstalled={}, importOwned={}, protectionRestored={}, createCalls={}, captures={}, additionalDevices={}, failures={}, result=0x{:08X}, importCell=0x{:X}, expectedExport=0x{:X}, device=0x{:X}, context=0x{:X}, swapChain=0x{:X}, featureLevel=0x{:X}, render={}x{}.",
            trigger ? trigger : "unknown",
            bootstrap.importInstalled,
            bootstrap.importOwned,
            bootstrap.importProtectionRestored,
            bootstrap.deviceCreationCalls,
            bootstrap.successfulCaptures,
            bootstrap.additionalDevicesIgnored,
            bootstrap.failedDeviceCreations,
            static_cast<std::uint32_t>(bootstrap.lastResult),
            bootstrap.importCell,
            bootstrap.expectedExport,
            bootstrap.device,
            bootstrap.immediateContext,
            bootstrap.swapChain,
            bootstrap.featureLevel,
            bootstrap.renderWidth,
            bootstrap.renderHeight);
        godrays::logging::info(
            "GFSDK probe snapshot [{}]: attempted={}, completed={}, succeeded={}, status={}, version=0x{:08X}/status={}, open=[{},{}], contexts=[0x{:X},0x{:X}], closeReverse=[{},{}], win32Error={}.",
            trigger ? trigger : "unknown",
            gfsdkProbe.attempted,
            gfsdkProbe.completed,
            gfsdkProbe.succeeded,
            godrays::render::gfsdkContextProbeStatusName(gfsdkProbe.status),
            gfsdkProbe.libraryVersion,
            gfsdkProbe.versionStatus,
            gfsdkProbe.firstOpenStatus,
            gfsdkProbe.secondOpenStatus,
            gfsdkProbe.firstContext,
            gfsdkProbe.secondContext,
            gfsdkProbe.secondCloseStatus,
            gfsdkProbe.firstCloseStatus,
            gfsdkProbe.win32Error);
        godrays::logging::info(
            "GFSDK offscreen lighting probe snapshot [{}]: staged={}, volumeStaged={}, prepared={}, attempted={}, completed={}, succeeded={}, status={}, library=[status={},version=0x{:08X}/{}], isolation=[ready={},result=0x{:08X}], open=[{},{}], closeReverse=[{},{}], resourceResult=0x{:08X}, shadow=0x{:X}, scene=[copied={},epoch={},color={}x{}/fmt{},depth={}x{}/fmt{}], RenderVolume=[blend={},targetRaySize={},gridResolution={},bias={}], ApplyLighting=[upsampleQuality={},blend={},blendState=null], readback=[issued={},completed={},attempts={},differingSamples={},maximumChannelDelta={}], visible=[ready={},composed={},terminal={},attempts={},frames={},inputRejects={},failures={}], report=[qualification={}/{}/{},visible={}/{}/{}].",
            trigger ? trigger : "unknown",
            gfsdkResourceProbe.staged,
            gfsdkResourceProbe.volumeStaged,
            gfsdkResourceProbe.prepared,
            gfsdkResourceProbe.attempted,
            gfsdkResourceProbe.completed,
            gfsdkResourceProbe.succeeded,
            godrays::render::gfsdkResourceProbeStatusName(
                gfsdkResourceProbe.status),
            godrays::render::gfsdkLibraryStatusName(
                gfsdkResourceProbe.libraryStatus),
            gfsdkResourceProbe.libraryVersion,
            gfsdkResourceProbe.libraryVersionStatus,
            gfsdkResourceProbe.stateIsolationReady,
            static_cast<std::uint32_t>(
                gfsdkResourceProbe.stateIsolationResult),
            gfsdkResourceProbe.openStatus[0],
            gfsdkResourceProbe.openStatus[1],
            gfsdkResourceProbe.closeStatus[1],
            gfsdkResourceProbe.closeStatus[0],
            static_cast<std::uint32_t>(
                gfsdkResourceProbe.resourceCreationResult),
            gfsdkResourceProbe.shadowSource,
            gfsdkResourceProbe.sceneInputsCopied,
            gfsdkResourceProbe.sceneDepthFrameEpoch,
            gfsdkResourceProbe.sceneColorWidth,
            gfsdkResourceProbe.sceneColorHeight,
            gfsdkResourceProbe.sceneColorFormat,
            gfsdkResourceProbe.sceneDepthWidth,
            gfsdkResourceProbe.sceneDepthHeight,
            gfsdkResourceProbe.sceneDepthFormat,
            gfsdkResourceProbe.volumeBlendFactor,
            gfsdkResourceProbe.targetRaySize,
            gfsdkResourceProbe.gridResolution,
            gfsdkResourceProbe.shadowBias,
            gfsdkResourceProbe.upsampleQuality,
            gfsdkResourceProbe.applyBlendFactor,
            gfsdkResourceProbe.readbackIssued,
            gfsdkResourceProbe.readbackCompleted,
            gfsdkResourceProbe.readbackAttempts,
            gfsdkResourceProbe.differingSamples,
            gfsdkResourceProbe.maximumChannelDelta,
            gfsdkResourceProbe.visibleReady,
            gfsdkResourceProbe.visibleComposed,
            gfsdkResourceProbe.visibleTerminal,
            gfsdkResourceProbe.visibleAttempts,
            gfsdkResourceProbe.visibleFrames,
            gfsdkResourceProbe.visibleInputRejects,
            gfsdkResourceProbe.visibleFailures,
            gfsdkResourceProbe.reportQueued,
            gfsdkResourceProbe.reportCompleted,
            gfsdkResourceProbe.reportQueueFailures,
            gfsdkResourceProbe.visibleReportQueued,
            gfsdkResourceProbe.visibleReportCompleted,
            gfsdkResourceProbe.visibleReportQueueFailures);
        godrays::logging::info(
            "DFComposite scene probe snapshot [{}]: sourceAccepted={}, completed={}, terminal={}, shaders=[all={},environment={},boundary={}], environmentBindings={}, qualifyingDraws={}, attempts={}, identity=[contract={},checksum={:08X},drawMethod={}], color=[{}x{},viewFmt={},textureFmt={}], depth=[{}x{},viewFmt={},textureFmt={}], output=[{}x{},viewFmt={},textureFmt={}].",
            trigger ? trigger : "unknown",
            dfCompositeScene.sourceAccepted,
            dfCompositeScene.completed,
            dfCompositeScene.terminal,
            dfCompositeScene.registeredShaders,
            dfCompositeScene.registeredEnvironmentShaders,
            dfCompositeScene.registeredBoundaryShaders,
            dfCompositeScene.environmentBindings,
            dfCompositeScene.qualifyingDraws,
            dfCompositeScene.acquisitionAttempts,
            dfCompositeScene.contractPlusOne,
            dfCompositeScene.checksumPrefix,
            dfCompositeScene.drawMethod,
            dfCompositeScene.colorWidth,
            dfCompositeScene.colorHeight,
            dfCompositeScene.colorViewFormat,
            dfCompositeScene.colorTextureFormat,
            dfCompositeScene.depthWidth,
            dfCompositeScene.depthHeight,
            dfCompositeScene.depthViewFormat,
            dfCompositeScene.depthTextureFormat,
            dfCompositeScene.outputWidth,
            dfCompositeScene.outputHeight,
            dfCompositeScene.outputViewFormat,
            dfCompositeScene.outputTextureFormat);
        godrays::logging::info(
            "Stereo submission snapshot [{}]: installed={}, fullOwned={}, specialOwned={}, invocations={}, full=0x{:X}, special=0x{:X}, original=0x{:X}, submittedTarget=[captured={},{}x{},format={}]; diagnostic enabled={}, initialized={}, initFailed={}, attempts={}, suppressed={}, draws={}, failures={}, shadow=[ready={},draws={}], overlayTarget={}x{}, format={}, result=0x{:08X}.",
            trigger ? trigger : "unknown",
            submission.installed,
            submission.fullCallOwned,
            submission.specialCallOwned,
            submission.wrapperInvocations,
            submission.fullCallsite,
            submission.specialCallsite,
            submission.submitTarget,
            submission.submittedTargetCaptured,
            submission.submittedTargetWidth,
            submission.submittedTargetHeight,
            submission.submittedTargetFormat,
            diagnostic.enabled,
            diagnostic.initialized,
            diagnostic.initializationFailed,
            diagnostic.renderAttempts,
            diagnostic.suppressedDraws,
            diagnostic.successfulDraws,
            diagnostic.failedDraws,
            diagnostic.shadowResourceReady,
            diagnostic.shadowSampleDraws,
            diagnostic.targetWidth,
            diagnostic.targetHeight,
            diagnostic.targetFormat,
            static_cast<std::uint32_t>(diagnostic.lastResult));
        godrays::logging::info(
            "Late GFSDK HDR composite snapshot [{}]: installed={}, owned={}, initialized={}, initFailed={}, callsite=0x{:X}, original=0x{:X}, invocations={}, attempts={}, draws={}, unavailable=[frame={},target={}], rejected={}, failures={}, target={}x{}/format{}, result=0x{:08X}.",
            trigger ? trigger : "unknown",
            gfsdkLateComposite.installed,
            gfsdkLateComposite.callOwned,
            gfsdkLateComposite.initialized,
            gfsdkLateComposite.initializationFailed,
            gfsdkLateComposite.callsite,
            gfsdkLateComposite.originalTarget,
            gfsdkLateComposite.hookInvocations,
            gfsdkLateComposite.frameAttempts,
            gfsdkLateComposite.framesComposited,
            gfsdkLateComposite.frameUnavailable,
            gfsdkLateComposite.targetUnavailable,
            gfsdkLateComposite.targetRejected,
            gfsdkLateComposite.drawFailures,
            gfsdkLateComposite.targetWidth,
            gfsdkLateComposite.targetHeight,
            gfsdkLateComposite.targetFormat,
            static_cast<std::uint32_t>(gfsdkLateComposite.lastResult));
        godrays::logging::info(
            "Depth diagnostic snapshot [{}]: installed={}, owned={}, requested={}, qualified={}, timedOut={}, hookCalls={}, attempts={}, matches={}, color={}x{} format={} bind=0x{:X}, depth={}x{} format={} bind=0x{:X} samples={}, DSV format={} dimension={} flags=0x{:X}, comparison={}, SRV bound={} format={} created={} result=0x{:08X}.",
            trigger ? trigger : "unknown",
            depth.installed,
            depth.callOwned,
            depth.captureRequested,
            depth.qualified,
            depth.timedOut,
            depth.hookInvocations,
            depth.captureAttempts,
            depth.matchingCaptures,
            depth.colorWidth,
            depth.colorHeight,
            depth.colorFormat,
            depth.colorBindFlags,
            depth.depthWidth,
            depth.depthHeight,
            depth.depthFormat,
            depth.depthBindFlags,
            depth.depthSampleCount,
            depth.depthViewFormat,
            depth.depthViewDimension,
            depth.depthViewFlags,
            depth.depthComparison,
            depth.shaderResourceBound,
            depth.shaderResourceFormat,
            depth.shaderResourceViewCreated,
            static_cast<std::uint32_t>(depth.shaderResourceResult));
        godrays::logging::info(
            "Stereo camera snapshot [{}]: valid={}, primaryDeterminant={}, compositeDeterminant=[{},{}], origin0=[{},{},{}], origin1=[{},{},{}].",
            trigger ? trigger : "unknown",
            camera.valid,
            camera.primaryDeterminant,
            camera.determinant[0],
            camera.determinant[1],
            camera.origin[0][0],
            camera.origin[0][1],
            camera.origin[0][2],
            camera.origin[1][0],
            camera.origin[1][1],
            camera.origin[1][2]);
        godrays::logging::info(
            "Stereo camera record algebra [{}]: matrix50Times90Error=[{},{}], matrix90Times50Error=[{},{}], eyeDifferences=[matrix50={},matrix90={},matrixD0={}].",
            trigger ? trigger : "unknown",
            camera.matrix50Times90Error[0],
            camera.matrix50Times90Error[1],
            camera.matrix90Times50Error[0],
            camera.matrix90Times50Error[1],
            camera.matrix50EyeDifference,
            camera.matrix90EyeDifference,
            camera.matrixD0EyeDifference);
        godrays::logging::info(
            "GFSDK ViewerDesc assembly [{}]: valid={}, status={}, dimensions=[perEye={}x{},stereoTarget={}x{}], cameraCompositionError=[{},{}]/ratio=[{},{}], absoluteCompositionError=[{},{}]/ratio=[{},{}].",
            trigger ? trigger : "unknown",
            viewerDescriptors.valid,
            godrays::render::gfsdkViewerDescStatusName(
                viewerDescriptors.status),
            viewerDescriptors.perEyeWidth,
            viewerDescriptors.perEyeHeight,
            viewerDescriptors.stereoTargetWidth,
            viewerDescriptors.stereoTargetHeight,
            viewerDescriptors.cameraCompositionError[0],
            viewerDescriptors.cameraCompositionError[1],
            viewerDescriptors.cameraCompositionToleranceRatio[0],
            viewerDescriptors.cameraCompositionToleranceRatio[1],
            viewerDescriptors.absoluteCompositionError[0],
            viewerDescriptors.absoluteCompositionError[1],
            viewerDescriptors.absoluteCompositionToleranceRatio[0],
            viewerDescriptors.absoluteCompositionToleranceRatio[1]);
        if (viewerDescriptors.valid) {
            for (std::size_t eye = 0;
                 eye < viewerDescriptors.eyes.size();
                 ++eye) {
                const auto& viewer = viewerDescriptors.eyes[eye];
                godrays::logging::info(
                    "GFSDK ViewerDesc eye {} [{}]: projectionRows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]], absoluteViewProjectionRow3=[{},{},{},{}], eyePosition=[{},{},{}].",
                    eye,
                    trigger ? trigger : "unknown",
                    viewer.projection[0],
                    viewer.projection[1],
                    viewer.projection[2],
                    viewer.projection[3],
                    viewer.projection[4],
                    viewer.projection[5],
                    viewer.projection[6],
                    viewer.projection[7],
                    viewer.projection[8],
                    viewer.projection[9],
                    viewer.projection[10],
                    viewer.projection[11],
                    viewer.projection[12],
                    viewer.projection[13],
                    viewer.projection[14],
                    viewer.projection[15],
                    viewer.viewProjection[12],
                    viewer.viewProjection[13],
                    viewer.viewProjection[14],
                    viewer.viewProjection[15],
                    viewer.eyePosition[0],
                    viewer.eyePosition[1],
                    viewer.eyePosition[2]);
            }
        }
        godrays::logging::info(
            "Godrays-data snapshot [{}]: status={}, initialized={}, valid={}, cacheFresh={}, source={}, cellOverride={}, defaults={}, sky=0x{:X}, mode={}, flags=0x{:X}, hour={}, weatherBlend={}, boundaries=[{},{},{},{}], slots=[{},{}], timeWeights=[{},{}], TES=0x{:X}, cell=0x{:X}, weather=[0x{:X},0x{:X}], cellGDRY=0x{:X}, weatherGDRY=[0x{:X},0x{:X},0x{:X},0x{:X}], contributionWeights=[{},{},{},{}], resolved={}, defaultContributions={}.",
            trigger ? trigger : "unknown",
            godrays::render::godraysDataStatusName(godraysData.status),
            godraysData.initialized,
            godraysData.valid,
            godraysData.boundaryCachesFresh,
            godraysData.usedCellPath ? "cell" : "weather",
            godraysData.cellOverridePresent,
            godraysData.usedDefaultParameters,
            godraysData.sky,
            godraysData.skyMode,
            godraysData.skyFlags,
            godraysData.gameHour,
            godraysData.weatherBlend,
            godraysData.timeBoundaries[0],
            godraysData.timeBoundaries[1],
            godraysData.timeBoundaries[2],
            godraysData.timeBoundaries[3],
            godraysData.firstTimeSlot,
            godraysData.secondTimeSlot,
            godraysData.firstTimeWeight,
            godraysData.secondTimeWeight,
            godraysData.tes,
            godraysData.cell,
            godraysData.currentWeather,
            godraysData.outgoingWeather,
            godraysData.cellGodrays,
            godraysData.weatherGodrays[0],
            godraysData.weatherGodrays[1],
            godraysData.weatherGodrays[2],
            godraysData.weatherGodrays[3],
            godraysData.contributionWeights[0],
            godraysData.contributionWeights[1],
            godraysData.contributionWeights[2],
            godraysData.contributionWeights[3],
            godraysData.resolvedContributions,
            godraysData.defaultContributions);
        godrays::logging::info(
            "Godrays medium [{}]: scattering=[{},{},{}], emission=[{},{},{}], extinction=[{},{},{}], phase=[forward={},back={}], intensity={}.",
            trigger ? trigger : "unknown",
            godraysData.medium[0],
            godraysData.medium[1],
            godraysData.medium[2],
            godraysData.medium[3],
            godraysData.medium[4],
            godraysData.medium[5],
            godraysData.medium[6],
            godraysData.medium[7],
            godraysData.medium[8],
            godraysData.medium[9],
            godraysData.medium[10],
            godraysData.intensity);
        godrays::logging::info(
            "GFSDK MediumDesc assembly [{}]: valid={}, status={}, airScatter=[{},{},{}], forwardScatter=[{},{},{}], backScatter=[{},{},{}], phase=[forward={},back={}], sigmaAbsorption=[{},{},{}], beginDistanceScale={}, sourceIntensity={}.",
            trigger ? trigger : "unknown",
            mediumDescriptor.valid,
            godrays::render::gfsdkMediumDescStatusName(
                mediumDescriptor.status),
            mediumDescriptor.descriptor.airScatter[0],
            mediumDescriptor.descriptor.airScatter[1],
            mediumDescriptor.descriptor.airScatter[2],
            mediumDescriptor.descriptor.forwardScatter[0],
            mediumDescriptor.descriptor.forwardScatter[1],
            mediumDescriptor.descriptor.forwardScatter[2],
            mediumDescriptor.descriptor.backScatter[0],
            mediumDescriptor.descriptor.backScatter[1],
            mediumDescriptor.descriptor.backScatter[2],
            mediumDescriptor.descriptor.forwardPhase,
            mediumDescriptor.descriptor.backPhase,
            mediumDescriptor.descriptor.sigmaAbsorption[0],
            mediumDescriptor.descriptor.sigmaAbsorption[1],
            mediumDescriptor.descriptor.sigmaAbsorption[2],
            mediumDescriptor.beginDistanceScale,
            mediumDescriptor.sourceIntensity);
        godrays::logging::info(
            "Directional-shadow snapshot [{}]: installed={}, owned=[{},{},{}], OMDetourInstalled={}, OMDetourOwned={}, PSResourceDetourInstalled={}, PSResourceDetourOwned={}, PSSamplerDetourInstalled={}, PSSamplerDetourOwned={}, PSCreateDetourInstalled={}, PSCreateDetourOwned={}, PSBindDetourInstalled={}, PSBindDetourOwned={}, DrawIndexedDetourInstalled={}, DrawIndexedDetourOwned={}, DrawDetourInstalled={}, DrawDetourOwned={}, deferredCovered={}, implementations=[PSBind={},OM={},PSResources={},PSSamplers={},DrawIndexed={},Draw={}], windows={}, correlationRearmed={}, requested={}, shaderReadableObserved={}, timedOut={}, invocations={}, depthBindAttempts={}, validDepthBinds={}, scopedDepthBinds={}, contextTypeFallbacks={}, unique={}, target=0x{:X}, PSCreate=[0x{:X},0x{:X}], PSBindTargets=[0x{:X},0x{:X}], PSBindPatches=[0x{:X},0x{:X}], DrawIndexedTargets=[0x{:X},0x{:X}], DrawIndexedPatches=[0x{:X},0x{:X}], DrawTargets=[0x{:X},0x{:X}], DrawPatches=[0x{:X},0x{:X}], OMTargets=[0x{:X},0x{:X}], OMPatches=[0x{:X},0x{:X}], PSResourceTargets=[0x{:X},0x{:X}], PSResourcePatches=[0x{:X},0x{:X}], PSSamplerTargets=[0x{:X},0x{:X}], PSSamplerPatches=[0x{:X},0x{:X}], calls=[0x{:X},0x{:X},0x{:X}], schedulingMask=0x{:X}, executorMask=0x{:X}, postProjectionCaptured={}, schedulingCounts=[{},{},{},{}], lastScheduling=[threaded={},immediateEligible={},secondary={}], lastSource={}, groupReadable={}, transformContract={}, group=0x{:X}, commandContext=0x{:X}, entries=0x{:X}, mask=0x{:X}, cascades={}.",
            trigger ? trigger : "unknown",
            shadow.installed,
            shadow.callOwned[0],
            shadow.callOwned[1],
            shadow.callOwned[2],
            shadow.outputMergerDetourInstalled,
            shadow.outputMergerDetourOwned,
            shadow.pixelShaderResourceDetourInstalled,
            shadow.pixelShaderResourceDetourOwned,
            shadow.pixelShaderSamplerDetourInstalled,
            shadow.pixelShaderSamplerDetourOwned,
            shadow.pixelShaderCreationDetourInstalled,
            shadow.pixelShaderCreationDetourOwned,
            shadow.pixelShaderBindDetourInstalled,
            shadow.pixelShaderBindDetourOwned,
            shadow.drawIndexedDetourInstalled,
            shadow.drawIndexedDetourOwned,
            shadow.drawDetourInstalled,
            shadow.drawDetourOwned,
            shadow.deferredContextCovered,
            shadow.pixelShaderBindDetourCount,
            shadow.outputMergerDetourCount,
            shadow.pixelShaderResourceDetourCount,
            shadow.pixelShaderSamplerDetourCount,
            shadow.drawIndexedDetourCount,
            shadow.drawDetourCount,
            shadow.captureWindowCount,
            shadow.correlationRearmed,
            shadow.captureRequested,
            shadow.qualified,
            shadow.timedOut,
            shadow.hookInvocations,
            shadow.captureAttempts,
            shadow.successfulCaptures,
            shadow.scopedCaptures,
            shadow.contextTypeDispatchFallbacks,
            shadow.uniqueResources,
            shadow.renderTarget,
            shadow.pixelShaderCreationTarget,
            shadow.pixelShaderCreationPatch,
            shadow.pixelShaderBindTargets[0],
            shadow.pixelShaderBindTargets[1],
            shadow.pixelShaderBindPatches[0],
            shadow.pixelShaderBindPatches[1],
            shadow.drawIndexedTargets[0],
            shadow.drawIndexedTargets[1],
            shadow.drawIndexedPatches[0],
            shadow.drawIndexedPatches[1],
            shadow.drawTargets[0],
            shadow.drawTargets[1],
            shadow.drawPatches[0],
            shadow.drawPatches[1],
            shadow.outputMergerTargets[0],
            shadow.outputMergerTargets[1],
            shadow.outputMergerPatches[0],
            shadow.outputMergerPatches[1],
            shadow.pixelShaderResourceTargets[0],
            shadow.pixelShaderResourceTargets[1],
            shadow.pixelShaderResourcePatches[0],
            shadow.pixelShaderResourcePatches[1],
            shadow.pixelShaderSamplerTargets[0],
            shadow.pixelShaderSamplerTargets[1],
            shadow.pixelShaderSamplerPatches[0],
            shadow.pixelShaderSamplerPatches[1],
            shadow.callsites[0],
            shadow.callsites[1],
            shadow.callsites[2],
            shadow.schedulingPathMask,
            shadow.executorObservationPathMask,
            shadow.postRenderCascadeProjectionCaptured,
            shadow.schedulingPathCounts[0],
            shadow.schedulingPathCounts[1],
            shadow.schedulingPathCounts[2],
            shadow.schedulingPathCounts[3],
            shadow.lastThreadedRenderer,
            shadow.lastImmediateExecutionEligible,
            shadow.lastSecondaryCommandMode,
            shadow.lastSourceIndex,
            shadow.groupReadable,
            shadow.cascadeTransformContractVerified,
            shadow.lastGroup,
            shadow.lastCommandContext,
            shadow.lastEntries,
            shadow.lastCascadeMask,
            shadow.lastCascadeCount);
        godrays::logging::info(
            "DFLight instanced-draw snapshot [{}]: DrawIndexedInstanced=[installed={},owned={},implementations={},targets=0x{:X}/0x{:X},patches=0x{:X}/0x{:X}], DrawInstanced=[installed={},owned={},implementations={},targets=0x{:X}/0x{:X},patches=0x{:X}/0x{:X}].",
            trigger ? trigger : "unknown",
            shadow.drawIndexedInstancedDetourInstalled,
            shadow.drawIndexedInstancedDetourOwned,
            shadow.drawIndexedInstancedDetourCount,
            shadow.drawIndexedInstancedTargets[0],
            shadow.drawIndexedInstancedTargets[1],
            shadow.drawIndexedInstancedPatches[0],
            shadow.drawIndexedInstancedPatches[1],
            shadow.drawInstancedDetourInstalled,
            shadow.drawInstancedDetourOwned,
            shadow.drawInstancedDetourCount,
            shadow.drawInstancedTargets[0],
            shadow.drawInstancedTargets[1],
            shadow.drawInstancedPatches[0],
            shadow.drawInstancedPatches[1]);
        for (std::uint32_t index = 0;
             index < shadow.uniqueResources;
             ++index) {
            const auto& resource = shadow.resources[index];
            godrays::logging::info(
                "Directional-shadow snapshot resource {}: id=0x{:X}, observations={}, firstWindow={}, firstProducerSequence={}, captureClasses=0x{:X}, contextTypes=0x{:X}, sources=0x{:X}, cascadeMask=0x{:X}, observedSliceMask=0x{:X}, renderTargets={}, {}x{}, format={}, bind=0x{:X}, samples={}, array={}, DSV format={}, dimension={}, slices=[{},{}], SRV format={}, viewCreated={}, viewResult=0x{:08X}, fullArrayCreated={}, fullArrayResult=0x{:08X}.",
                index,
                resource.identity,
                resource.observations,
                resource.firstCaptureWindow,
                resource.firstProducerSequence,
                resource.captureClassMask,
                resource.contextTypeMask,
                resource.sourceMask,
                resource.cascadeMask,
                resource.observedArraySliceMask,
                resource.renderTargetCount,
                resource.width,
                resource.height,
                resource.textureFormat,
                resource.bindFlags,
                resource.sampleCount,
                resource.textureArraySize,
                resource.viewFormat,
                resource.viewDimension,
                resource.firstArraySlice,
                resource.viewArraySize,
                resource.shaderResourceFormat,
                resource.shaderResourceViewCreated,
                static_cast<std::uint32_t>(
                    resource.shaderResourceResult),
                resource.fullArrayShaderResourceViewCreated,
                static_cast<std::uint32_t>(
                    resource.fullArrayShaderResourceResult));
        }
        for (std::uint32_t index = 0;
             index < shadow.lastCascadeCount &&
             index < shadow.cascades.size();
             ++index) {
            const auto& cascade = shadow.cascades[index];
            const auto& primary = cascade.primaryExecutor;
            const auto& secondary = cascade.secondaryExecutor;
            godrays::logging::info(
                "Directional-shadow snapshot cascade {} data: active={}, readable={}, validity=[split={},bounds={},ordered={},nativeProjectionFinite={},nativeProjectionPopulated={},builderBasis={},builderPosition={},nodeMatrix={},nodePosition={},crop={},vectors={}], split={}, lightBounds=[{},{},{},{},{},{}], nodePosition=[{},{},{}], crop=[{},{},{},{}], texelScale={}, quantizer={}, quantized=[{},{},{},{}].",
                index,
                cascade.active,
                cascade.readable,
                cascade.splitFinite,
                cascade.lightSpaceBoundsFinite,
                cascade.lightSpaceBoundsOrdered,
                cascade.nativeProjectionFinite,
                cascade.nativeProjectionPopulated,
                cascade.builderBasisFinite,
                cascade.builderPositionFinite,
                cascade.transformFinite,
                cascade.positionFinite,
                cascade.cropFinite,
                cascade.transformedVectorsFinite,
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
            godrays::logging::info(
                "Directional-shadow snapshot cascade {} projection builder input: basis=[[{},{},{}],[{},{},{}],[{},{},{}]], position=[{},{},{}].",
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
            godrays::logging::info(
                "Directional-shadow snapshot cascade {} native projection: rows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]].",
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
            godrays::logging::info(
                "Directional-shadow snapshot cascade {} matrix: rows=[[{},{},{},{}],[{},{},{},{}],[{},{},{},{}]], transformed=[{},{},{},{}]/[{},{},{},{}].",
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
            godrays::logging::info(
                "Directional-shadow snapshot cascade {}: readable={}, camera=0x{:X}, primary=[object=0x{:X},vtable=0x{:X},dispatch=0x{:X},readable={},executable={},owned={}], secondary=[object=0x{:X},vtable=0x{:X},dispatch=0x{:X},readable={},executable={},owned={}].",
                index,
                cascade.readable,
                cascade.camera,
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
        godrays::render::logDFLightShadowDiagnosticSnapshot(trigger);

        if (bootstrap.importInstalled && !bootstrap.importOwned) {
            godrays::logging::critical(
                "D3D11 creation-import ownership was lost after installation; no renderer mutation is permitted.");
        }
        if (submission.installed &&
            (!submission.fullCallOwned || !submission.specialCallOwned)) {
            godrays::logging::critical(
                "Stereo submission ownership was lost after installation; diagnostic image mutation is no longer trustworthy.");
        }
        if (depth.installed && !depth.callOwned) {
            godrays::logging::critical(
                "Depth-resource callsite ownership was lost after installation.");
        }
        if (sunbeamsWorld.installed && !sunbeamsWorld.branchOwned) {
            godrays::logging::critical(
                "Retained Sunbeams world-projection callsite ownership was lost after installation.");
        }
        if (shadow.installed &&
            !std::all_of(
                shadow.callOwned.begin(),
                shadow.callOwned.end(),
                [](bool owned) { return owned; })) {
            godrays::logging::critical(
                "Directional-shadow callsite ownership was lost after installation.");
        }
        if (shadow.outputMergerDetourInstalled &&
            !shadow.outputMergerDetourOwned) {
            godrays::logging::critical(
                "Directional-shadow output-merger detour ownership was lost after installation.");
        }
        if ((shadow.drawIndexedDetourInstalled &&
                !shadow.drawIndexedDetourOwned) ||
            (shadow.drawDetourInstalled && !shadow.drawDetourOwned) ||
            (shadow.drawIndexedInstancedDetourInstalled &&
                !shadow.drawIndexedInstancedDetourOwned) ||
            (shadow.drawInstancedDetourInstalled &&
                !shadow.drawInstancedDetourOwned)) {
            godrays::logging::critical(
                "DFLight draw detour ownership was lost after installation.");
        }
        if (dFLight.installed && !dFLight.vtableOwned) {
            godrays::logging::critical(
                "DFLight shadow-constant vtable ownership was lost after installation.");
        }
    }

    void F4SEAPI onF4SEMessage(
        F4SE::MessagingInterface::Message* message) noexcept
    {
        if (!message) {
            return;
        }

        if (message->type == F4SE::MessagingInterface::kGameDataReady ||
            message->type == F4SE::MessagingInterface::kPostLoadGame ||
            message->type == F4SE::MessagingInterface::kNewGame) {
            godrays::runtime::refreshSunbeamsAvailabilityGate();
            const auto sunbeams =
                godrays::runtime::sunbeamsAvailabilitySnapshot();
            godrays::render::setSunbeamsOwnedRendererEnabled(
                sunbeams.godraysRequested);
            if (!sunbeams.godraysRequested) {
                godrays::runtime::setCustomAtmosphereEnabled(false);
            }
            (void)godrays::render::prepareShadowResourceDiagnostic();
        }

        switch (message->type) {
        case F4SE::MessagingInterface::kPostPostLoad:
            logRendererSnapshot("PostPostLoad");
            break;
        case F4SE::MessagingInterface::kGameDataReady:
            logRendererSnapshot("GameDataReady");
            break;
        case F4SE::MessagingInterface::kPostLoadGame:
            logRendererSnapshot("PostLoadGame");
            break;
        case F4SE::MessagingInterface::kNewGame:
            logRendererSnapshot("NewGame");
            break;
        default:
            break;
        }
    }
}

extern "C" __declspec(dllexport) bool F4SEAPI F4SEPlugin_Query(
    const F4SE::QueryInterface* a_f4se,
    F4SE::PluginInfo* a_info) noexcept
{
    try {
        if (!a_f4se || !a_info) {
            return false;
        }

        godrays::logging::init();
        godrays::logging::info(
            "=== FO4VR Godrays v{} query ===",
            godrays::version::string);

        a_info->infoVersion = F4SE::PluginInfo::kVersion;
        a_info->name = "FO4VR Godrays";
        a_info->version = godrays::version::packed;

        if (a_f4se->IsEditor()) {
            godrays::logging::critical("Editor runtime is unsupported.");
            return false;
        }
        if (!REL::Module::IsVR()) {
            godrays::logging::critical("Fallout 4 VR runtime is required.");
            return false;
        }

        // F4SEVR 0.6.21 publishes its flat-compatible loader version here;
        // this is intentionally separate from the Fallout4VR.exe version.
        const auto requiredRuntime = F4SE::RUNTIME_1_10_138;
        if (a_f4se->RuntimeVersion() < requiredRuntime) {
            godrays::logging::critical(
                "Unsupported F4SE compatibility runtime {} (need >= {}).",
                a_f4se->RuntimeVersion().string(),
                requiredRuntime.string());
            return false;
        }

        const auto executableVersion = REL::Module::get().version();
        if (executableVersion != F4SE::RUNTIME_VR_1_2_72) {
            godrays::logging::critical(
                "Only Fallout4VR.exe 1.2.72 is supported; executable={}, F4SE compatibility runtime={}.",
                executableVersion.string(),
                a_f4se->RuntimeVersion().string());
            return false;
        }

        godrays::logging::info(
            "Runtime gate passed: Fallout4VR.exe {}, F4SE compatibility runtime {}.",
            executableVersion.string(),
            a_f4se->RuntimeVersion().string());
        return true;
    } catch (const std::exception& error) {
        reportPluginBoundaryFailure("F4SEPlugin_Query", error.what());
        return false;
    } catch (...) {
        reportPluginBoundaryFailure("F4SEPlugin_Query", nullptr);
        return false;
    }
}

extern "C" __declspec(dllexport) bool F4SEAPI F4SEPlugin_Load(
    const F4SE::LoadInterface* a_f4se) noexcept
{
    bool listenerRegistered{};
    bool sunbeamsGateStarted{};
    bool nativeFogOwnershipStarted{};
    try {
        if (!a_f4se) {
            return false;
        }
        F4SE::Init(a_f4se, false);

        if (!godrays::render::initializeGodraysDataDiagnostic()) {
            godrays::logging::critical(
                "Verified FO4VR Godrays-data identity could not be acquired; refusing to read weather or cell rendering parameters.");
            return false;
        }

        if (!godrays::render::initializeStereoCameraReader()) {
            godrays::logging::critical(
                "Verified FO4VR stereo-camera identity could not be acquired; refusing to install renderer hooks.");
            return false;
        }

        sunbeamsGateStarted =
            godrays::runtime::startSunbeamsAvailabilityGate();
        if (!sunbeamsGateStarted) {
            godrays::logging::critical(
                "Verified FO4VR sunbeams availability ownership could not be acquired; refusing to install renderer hooks.");
            return false;
        }
        const auto godraysPolicy =
            godrays::runtime::sunbeamsAvailabilitySnapshot();
        godrays::render::setSunbeamsOwnedRendererEnabled(
            godraysPolicy.godraysRequested);
        godrays::render::setStereoDiagnosticOverlayEnabled(false);

        if (!godrays::render::prepareSunbeamsStereoFix()) {
            godrays::runtime::restoreSunbeamsAvailabilityGate();
            sunbeamsGateStarted = false;
            godrays::logging::critical(
                "Retained Sunbeams eye-local stereo shader could not be prepared; refusing to expose an uncorrected availability gate.");
            return false;
        }
        if (!godrays::render::prepareSunbeamsOwnedRenderer()) {
            godrays::runtime::restoreSunbeamsAvailabilityGate();
            sunbeamsGateStarted = false;
            godrays::logging::critical(
                "Owned Godrays shaders could not be prepared; refusing to replace the retained Sunbeams output without a complete visible path.");
            return false;
        }

        if (!godrays::render::installEarlyD3D11Bootstrap()) {
            godrays::runtime::restoreSunbeamsAvailabilityGate();
            sunbeamsGateStarted = false;
            godrays::logging::critical(
                "Verified D3D11 creation-import ownership could not be acquired; refusing a diagnostic-only partial load.");
            return false;
        }

        F4SE::AllocTrampoline(256);
        const auto sunbeamsWorldInstalled =
            godrays::render::installSunbeamsWorldFix();
        godrays::render::setSunbeamsStereoFixEnabled(
            sunbeamsWorldInstalled);
        if (!sunbeamsWorldInstalled) {
            godrays::logging::critical(
                "Verified retained Sunbeams world-projection ownership could not be acquired; retaining Bethesda's stock Sunbeams shader while continuing the independent renderer pipeline.");
        }
        if (!godrays::render::installStereoSubmissionHooks()) {
            godrays::logging::critical(
                "Verified stereo submission ownership could not be acquired; retaining only process-lifetime hook residency required for safety.");
            return godrays::render::ownsD3D11CreationImport() ||
                godrays::render::ownsSunbeamsWorldFixHook() ||
                godrays::render::ownsStereoSubmissionHooks();
        }
        if constexpr (gfsdkLateCompositeEnabledForCurrentRuntime) {
            if (!godrays::render::installGfsdkLateCompositeHook()) {
                godrays::logging::critical(
                    "Verified late GFSDK HDR composite ownership could not be acquired; retaining process-lifetime hook residency required for safety.");
                return godrays::render::ownsD3D11CreationImport() ||
                    godrays::render::ownsSunbeamsWorldFixHook() ||
                    godrays::render::ownsStereoSubmissionHooks() ||
                    godrays::render::ownsGfsdkLateCompositeHook();
            }
        } else {
            godrays::logging::info(
                "Late GFSDK renderer-tail hook is not installed; the verified callsite remains engine-owned.");
        }
        godrays::logging::info(
            "GFSDK runtime execution is disabled; visible Godrays are owned exclusively by the custom DFLight world-volume path.");
        if (!godrays::render::installDepthResourceDiagnostic()) {
            godrays::logging::critical(
                "Verified depth-resource diagnostic ownership could not be acquired; retaining process-lifetime hook residency required for safety.");
            return godrays::render::ownsD3D11CreationImport() ||
                godrays::render::ownsSunbeamsWorldFixHook() ||
                godrays::render::ownsStereoSubmissionHooks() ||
                godrays::render::ownsGfsdkLateCompositeHook() ||
                godrays::render::ownsDepthResourceDiagnosticHook();
        }
        if (!godrays::render::installShadowResourceDiagnostic()) {
            godrays::logging::critical(
                "Verified directional-shadow resource diagnostic ownership could not be acquired; retaining process-lifetime hook residency required for safety.");
            return godrays::render::ownsD3D11CreationImport() ||
                godrays::render::ownsSunbeamsWorldFixHook() ||
                godrays::render::ownsStereoSubmissionHooks() ||
                godrays::render::ownsGfsdkLateCompositeHook() ||
                godrays::render::ownsDepthResourceDiagnosticHook() ||
                godrays::render::ownsShadowResourceDiagnosticHooks();
        }
        if (!godrays::render::installDFLightShadowDiagnostic()) {
            godrays::logging::critical(
                "Verified DFLight shadow-constant/t5 diagnostic ownership could not be acquired; retaining process-lifetime hook residency required for safety.");
            return godrays::render::ownsD3D11CreationImport() ||
                godrays::render::ownsSunbeamsWorldFixHook() ||
                godrays::render::ownsStereoSubmissionHooks() ||
                godrays::render::ownsGfsdkLateCompositeHook() ||
                godrays::render::ownsDepthResourceDiagnosticHook() ||
                godrays::render::ownsShadowResourceDiagnosticHooks() ||
                godrays::render::ownsDFLightShadowDiagnosticHook();
        }

        nativeFogOwnershipStarted =
            godrays::runtime::startNativeFogOwnership(false);
        if (!nativeFogOwnershipStarted) {
            godrays::render::setSunbeamsOwnedRendererEnabled(false);
            godrays::logging::critical(
                "Verified native fog ownership could not be acquired; the custom atmosphere is disabled to prevent double fog.");
            return godrays::render::ownsD3D11CreationImport() ||
                godrays::render::ownsSunbeamsWorldFixHook() ||
                godrays::render::ownsStereoSubmissionHooks() ||
                godrays::render::ownsGfsdkLateCompositeHook() ||
                godrays::render::ownsDepthResourceDiagnosticHook() ||
                godrays::render::ownsShadowResourceDiagnosticHooks() ||
                godrays::render::ownsDFLightShadowDiagnosticHook();
        }

        const auto* messaging = F4SE::GetMessagingInterface();
        listenerRegistered = messaging &&
            messaging->RegisterListener(onF4SEMessage);
        if (!listenerRegistered) {
            godrays::logging::critical(
                "F4SE messaging registration failed after renderer-hook ownership transfer; retaining residency while any process-lifetime hook remains installed.");
            return godrays::render::ownsD3D11CreationImport() ||
                godrays::render::ownsSunbeamsWorldFixHook() ||
                godrays::render::ownsStereoSubmissionHooks() ||
                godrays::render::ownsGfsdkLateCompositeHook() ||
                godrays::render::ownsDepthResourceDiagnosticHook() ||
                godrays::render::ownsShadowResourceDiagnosticHooks() ||
                godrays::render::ownsDFLightShadowDiagnosticHook();
        }

        godrays::logging::info(
            "FO4VR Godrays loaded: retainedWorldProjection={}, retainedStereoReplacement={}, stereo depth reconstruction, native DFLight shadow projection, weather/cell Godrays data, and bounded dual-context GFSDK restoration are initialized.",
            sunbeamsWorldInstalled,
            sunbeamsWorldInstalled);
        return true;
    } catch (const std::exception& error) {
        reportPluginBoundaryFailure("F4SEPlugin_Load", error.what());
    } catch (...) {
        reportPluginBoundaryFailure("F4SEPlugin_Load", nullptr);
    }

    // F4SEVR does not expose listener unregistration. Never let the loader
    // unload a registered callback, an owned IAT hook, or a patched callsite.
    const auto residentHooksOwned =
        godrays::render::ownsD3D11CreationImport() ||
        godrays::render::ownsSunbeamsWorldFixHook() ||
        godrays::render::ownsStereoSubmissionHooks() ||
        godrays::render::ownsGfsdkLateCompositeHook() ||
        godrays::render::ownsDepthResourceDiagnosticHook() ||
        godrays::render::ownsShadowResourceDiagnosticHooks() ||
        godrays::render::ownsDFLightShadowDiagnosticHook();
    if (sunbeamsGateStarted && !listenerRegistered &&
        !residentHooksOwned) {
        if (nativeFogOwnershipStarted) {
            godrays::runtime::restoreNativeFogOwnership();
        }
        godrays::runtime::restoreSunbeamsAvailabilityGate();
    }
    return listenerRegistered || residentHooksOwned;
}
