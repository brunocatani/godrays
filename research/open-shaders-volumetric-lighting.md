# OpenShaders volumetric-lighting research

## Scope and source authority

This document records a local-source analysis of OpenShaders' Skyrim
volumetric-lighting implementations and compares them with the independent
FO4VR Godrays plugin.

Local source:

- Repository: `F:\fo4dev\skirymvr_mods\source_mods\open-shaders`
- Branch: `dev`
- Commit: `39ecb68e`
- Tag: `dev-latest`
- Remote: `https://github.com/alandtse/open-shaders`

No web source was needed. The source tree contains the current C++, packaged
HLSL, feature configuration, commit history, and restored VR implementation.

## OpenShaders has two different volumetric systems

### Engine-hosted 3D volumetric lighting

The core `VolumetricLighting` feature extends Skyrim's native volumetric
renderer. It does not create the entire pipeline independently. Skyrim owns:

- the volumetric-lighting descriptor;
- the low, medium, and high 3D volume dimensions;
- the 3D density textures and lookup textures;
- the weather-driven volumetric-lighting state;
- the pass sequence and image-space targets;
- the render function that submits the complete effect.

OpenShaders enables the dormant VR settings, changes the VR submission point,
replaces the shaders through its shader cache, and patches inefficient engine
dispatch behavior.

The default custom-size model is 320 x 192 x 90. Exterior and interior
quality are selected independently. Interior rendering is enabled only when
the cell has a usable sun/sky contract.

### Self-owned Effects11 volumetric rays

`Effects11::DrawVolumetricRays` is a separate post-processing implementation.
It owns its half-resolution targets, raymarch, blur passes, and additive
composite. It does not depend on Skyrim's 3D volumetric renderer.

This path is currently flat-only because `Effects11` does not override
`SupportsVR()`. Its shaders use a single framebuffer inverse matrix and do not
implement packed-stereo eye selection or eye-boundary protection.

It also does not sample Skyrim's normal object-shadow cascades in its
raymarch. The compiled options add terrain and cloud shadows. Therefore, it
cannot replace the roof, window, and object occlusion already working in the
FO4VR plugin without substantial changes.

## Primary 3D pipeline

### VR scheduling correction

Commit `a57655e7` is the key movement fix:

1. The original Skyrim VR volumetric-lighting call is skipped.
2. A later call immediately after scene-depth rendering is hooked.
3. The original depth operation runs first.
4. Volumetric lighting is then submitted with `WorldRootCamera()`.

The source states the invariant directly: volumetric lighting is moved after
depth so its camera matches the rest of the scene.

This is more important than any shader-side camera compensation. It ensures
that the scene depth, stereo camera, and volumetric reconstruction belong to
one render state.

OpenShaders also blocks one VR `CopyResource` operation when dynamic
resolution and volumetric lighting are active. That copy would replace the
correctly scaled main-copy resource after the apply pass and break the depth
contract used by a later full-screen VR stage.

### Availability and quality state

The VR feature enables five startup/runtime gates:

- `bEnableVolumetricLighting:Display`
- `bVolumetricLightingEnable:Display`
- `bVolumetricLightingUpdateWeather:Display`
- `bVLWeatherUpdate`
- the relocated Papyrus volumetric-lighting enable byte

VR target allocation is startup-owned, so exterior/interior enable changes
are restart-gated. Quality changes update the engine descriptor and high-size
record.

### Density generation

`ISVolumetricLightingGenerateCS.hlsl` writes one scalar per froxel into a 3D
texture.

Inputs:

- base directional shadow texture array;
- volumetric-lighting shadow texture array;
- inverse depth-repartition 1D texture;
- animated 3D density-noise texture;
- per-eye view-projection and inverse view-projection matrices;
- three per-eye light-projection matrices;
- cascade split distances and count;
- directional-light direction;
- volume dimensions;
- per-eye wind and camera-position adjustment;
- density and phase controls.

For each froxel it:

1. Converts packed stereo X to an eye index.
2. Converts packed UV into eye-local UV.
3. Uses inverse repartition to map the volume Z slice to scene depth.
4. Reconstructs the position with that eye's inverse view-projection matrix.
5. Reprojects with the same eye's current view-projection matrix for cascade
   selection.
6. Selects one of up to three shadow cascades.
7. Projects the position with the matching eye/cascade light matrix.
8. Samples the base and optional volumetric shadow maps.
9. Samples animated 3D density noise.
10. Applies altitude attenuation.
11. Evaluates the configured directional phase term.
12. Writes visibility times density times phase into the 3D volume.

The current shader uses eight small sub-voxel step coefficients selected by
the engine iteration index. These offsets distribute sampling within a cell.

### Depth integration

`ISVolumetricLightingRaymarchCS.hlsl` performs an in-place prefix sum along
the complete volume Z dimension. One thread owns an X/Y column and loops from
slice 1 to the last slice.

Commit `bcf54052` replaced the former per-slice ping-pong dispatches with this
single column pass. The C++ patches the engine loop so the new compute shader
is dispatched once.

### Volume application and temporal history

`ISApplyVolumetricLighting.hlsl` converts the integrated 3D volume into a 2D
scalar volumetric-lighting target.

It:

1. Reads current scene depth with dynamic-resolution correction.
2. Rejects invalid near-zero VR depth.
3. Converts depth to the volume Z coordinate through the repartition table.
4. Samples the packed-stereo 3D volume at current UV and repartitioned Z.
5. Applies intensity and a small noise-gradient threshold.
6. Reprojects the current pixel into previous history with the motion vector.
7. In VR, applies motion in eye-local UV and converts back to the same packed
   eye region.
8. Samples previous scalar lighting and previous depth.
9. Rejects history outside the eye or with invalid VR depth.
10. Reduces history weight when current and previous depth disagree.

Commit `75d79dc5` is the explicit VR ghosting correction. It prevents motion
vectors from treating the side-by-side packed target as one mono viewport.

### Bilateral blur

Horizontal and vertical compute passes operate on the 2D scalar result. Each
pass uses five weighted taps: center, plus/minus 6 pixels, and plus/minus 12
pixels.

The blur is accepted only when the center depth is close to the four neighbor
depths. This prevents light from bleeding across strong geometry edges.

The current OpenShaders blur does not explicitly clamp horizontal reads to an
eye half. A FO4VR port must add that rule; depth rejection alone is not a
sufficient stereo-seam invariant.

### Final composition

The composite pass reads the scalar volumetric-lighting texture, multiplies
it by the current volumetric-lighting color, optionally applies Effects11
color controls, and combines lens flare when present.

The important ownership rule is that scattering is produced separately from
scene color. The Godray algorithm does not need to copy, sanitize, or replace
the HDR scene while it calculates visibility.

## Effects11 self-owned pipeline

The Effects11 path is useful as an ownership reference even though its current
shader is not VR-capable.

### Resources

- Half-resolution `R16_FLOAT` scattering A texture with RTV/SRV/UAV.
- Half-resolution `R16_FLOAT` scattering B texture with SRV/UAV.
- Half-resolution `R32_FLOAT` raymarch-depth texture with RTV/SRV.
- A 16-byte blur-dimensions constant buffer.
- An RGB-only one-plus-one additive blend state.

### Pass order

1. Half-resolution raymarch writes scattering and the receiver depth as MRTs.
2. Horizontal depth-aware blur writes A to B.
3. Vertical depth-aware blur writes B to A.
4. Full-resolution apply performs a four-tap depth-aware bilateral upsample.
5. The colored result is added to the main HDR render target.

### Raymarch math

- Sixteen samples.
- Quadratic sample placement concentrates work near the camera.
- Interleaved-gradient noise selects a position within each interval.
- Beer-Lambert transmittance is accumulated analytically per interval.
- The current shader adds terrain and cloud visibility, then squares the
  result. It does not sample normal object-shadow cascades.

### Applicability to FO4VR

The resource ownership and pass decomposition are directly useful. The
current HLSL is not directly portable because it:

- has no packed-stereo eye selection;
- uses one inverse camera matrix;
- has no eye-stable noise coordinate;
- does not constrain half-resolution blur and upsample taps to one eye;
- lacks DFLight object-shadow sampling;
- is not registered as a VR-supported feature.

## Separate Volumetric Shadows feature

OpenShaders' `VolumetricShadows` is not the shadow producer used by the main
3D volumetric-lighting generate shader. It is a shared soft-shadow service for
effects such as particles and decals.

It:

- downsamples two directional cascades to 512 x 512 and 256 x 256;
- stores first and second depth moments in `R16G16_UNORM`;
- combines the normal and ESRAM shadow inputs;
- applies an 11 x 11 separable Gaussian blur;
- exposes variance-shadow-map sampling with cascade blending and distance
  fade.

This can later reduce grid aliasing and shadow-step terraces in Godrays, but it
introduces VSM light bleeding and should not replace the current verified
comparison-shadow path until the core renderer is stable.

## Reverted experimental work

Commit `b14d1445` added approximate multiple scattering, alternate phase
functions, motion-sensitive temporal weighting, interleaved noise in the
volume, and an adaptive transmittance formula. Commit `398f552d` reverted the
complete change.

These formulas are not current OpenShaders authority and must not be copied as
validated improvements.

## Comparison with the current FO4VR implementation

### Current strengths

- Exact identification of FO4VR `ImageSpace[126]`.
- Correct packed-stereo scene input/output discovery.
- Verified per-eye camera reconstruction from native constants.
- Verified two-cascade DFLight shadow atlas and comparison sampler.
- World-anchored shafts through normal object occluders.
- Receiver-independent optical-distance sampling.
- Shadow-transition refinement.
- No deliberate cross-eye sampling.

### Current weaknesses

- The complete 32-sample integration runs at full packed resolution.
- Scattering and scene transfer are combined in one replacement pixel shader.
- The effect depends on Bethesda's retained Sunbeams scheduling gate.
- There is no independent scalar scattering target.
- There is no depth-aware spatial filtering or bilateral upsample.
- There is no verified temporal-history contract.
- Translation changes receiver ray length and can move coarse integration
  transitions, producing the remaining layer/step artifact.
- The active GFSDK diagnostic still performs offscreen work even though its
  output is not part of the visible effect.

## FO4VR-native design selected from the comparison

The correct design is a hybrid, not a direct copy.

Retain from the FO4VR plugin:

- exact DFLight resource qualification;
- per-eye native camera reconstruction;
- per-eye cascade projection;
- object-shadow comparison sampling;
- current Godrays light direction and intensity data;
- fail-closed input validation.

Adopt from OpenShaders:

- submit after a current packed depth and camera contract is complete;
- calculate scattering into a plugin-owned scalar target;
- keep scene color out of the integration shader;
- run at reduced resolution;
- store receiver depth with scattering;
- apply depth-aware separable filtering;
- use a depth-aware bilateral full-resolution upsample;
- composite RGB additively into a verified HDR target;
- keep every packed-stereo operation within its eye half;
- add temporal history only after FO4VR motion-vector and previous-depth
  ownership are independently verified.

Do not adopt:

- Skyrim relocation IDs or descriptor layouts;
- Skyrim engine-owned 3D target assumptions;
- Effects11's mono reconstruction;
- terrain/cloud-only visibility as a substitute for DFLight object shadows;
- the reverted experimental multiple-scattering/adaptive formulas;
- blur reads that can cross the packed-stereo seam.

## Implementation sequence

1. Remove all GFSDK execution from the independent visible/test runtime while
   preserving source files as research evidence until the new renderer is
   validated.
2. Keep the current world-volume rays as the behavioral reference.
3. Use the already qualified complete DFComposite exit as the first
   after-depth, packed-scene scheduling boundary.
4. Create half-resolution packed-stereo scalar scattering and receiver-depth
   targets.
5. Port the current DFLight object-shadow integration into the half-resolution
   raymarch.
6. Add stereo-seam-safe horizontal and vertical bilateral filtering.
7. Add a full-resolution bilateral upsample and bounded additive HDR
   composition.
8. Change the retained Sunbeams replacement to scene-copy-only or skip it once
   the independent pass proves stable.
9. Remove the `bUseSunbeams` dependency only after the independent pass runs
   without it.
10. Verify sky stability, eye agreement, rotation stability, translation
    stability, shaft shape, and performance before integrating with the FO4VR
    Community Shaders port.

## Immediate conclusion

OpenShaders confirms that the remaining problem is primarily pass ownership
and reconstruction architecture, not a missing GFSDK switch. The production
direction should be a custom FO4VR Godray renderer with its own scattering
resources and additive composite, scheduled from a verified current-depth
boundary.

## Implemented follow-up: 0.18.0

The selected design is now implemented as a fully plugin-owned 3D froxel
pipeline. See `full-froxel-implementation.md` for the resource, shader,
state-ownership, source-selection, and runtime-validation contracts.

The earlier comparison section describes the pre-0.18.0 renderer and is kept
as historical reasoning. Its listed weaknesses no longer describe the active
source.
