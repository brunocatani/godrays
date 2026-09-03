# FO4VR scalar Godray froxel implementation

## Scope correction after the 0.18.0 runtime test

The original title and several uses of `full` were too broad. Version 0.18.0
owns the complete scalar Godray froxel path, from generation to additive
composition. It does not implement the complete OpenShaders Exponential
Height Fog participating-medium system.

It has one scalar direct-sun lighting channel. It does not have independent
RGB scattering, extinction, transmittance, weather density, height fog, IBL,
skylighting, cloud modulation, or local lights.

See `froxel-fidelity-and-community-integration.md` for the runtime fidelity
analysis and the complete implementation gap.

## Source authority

The implementation uses local OpenShaders commit `39ecb68e` as the pipeline
reference and current FO4VR runtime evidence as the data/layout authority.

No external web source was used.

OpenShaders source stages used as references:

- `ISVolumetricLightingGenerateCS.hlsl`
- `ISVolumetricLightingRaymarchCS.hlsl`
- `ISApplyVolumetricLighting.hlsl`
- `ISVolumetricLightingBlurHCS.hlsl`
- `ISVolumetricLightingBlurVCS.hlsl`
- `ISCompositeLensFlareVolumetricLighting.hlsl`
- the VR scheduling and history fixes in `VolumetricLighting.cpp`

## Implemented FO4VR pipeline

The visible path is now:

1. The retained ImageSpace 126 host copies the HDR scene unchanged.
2. The plugin captures the exact current packed depth, DFLight shadow array,
   comparison sampler, Sunbeams constants, and native stereo/camera buffers.
3. A compute pass fills a packed-stereo 3D density volume.
4. A second compute pass performs an in-place prefix integration through Z.
5. A half-resolution pixel pass samples the integrated volume at receiver
   depth and stores scalar lighting plus receiver depth.
6. Eye-local temporal reprojection resolves the current scalar target.
7. Horizontal and vertical depth-aware filters soften the resolved target.
8. A four-tap bilateral upsample reconstructs full resolution.
9. FO4 Sunbeams RGB color and intensity are added to the verified HDR target.

## Froxel contract

- Per eye: 320 x 192 x 96.
- Packed stereo: 640 x 192 x 96.
- Format: `R16_FLOAT`.
- Bindings: shader resource plus typed unordered access.
- X 0 through 319 belongs to eye 0.
- X 320 through 639 belongs to eye 1.
- Generation and application clamp all filtered X coordinates to the owning
  eye half.

The dimensions follow OpenShaders' high-quality 320 x 192 base and increase Z
from 90 to 96 for exact compute-group coverage and slightly finer optical
resolution.

## Depth repartition

OpenShaders uses engine-owned inverse-repartition and repartition textures.
FO4VR has no verified equivalent resource. The plugin therefore uses an exact
analytic pair based on the validated Beer-Lambert medium:

- volume slice edges are uniform in transmittance;
- generation converts each slice interval into eye distance;
- application converts receiver eye distance back to the same optical
  fraction;
- the first partial slice is scaled explicitly;
- the final volume coordinate is aligned to 3D texel centers.

This retains the translation stability validated in 0.17.121 without an
unverified lookup texture.

## Shadow and camera authority

Skyrim shadow descriptors and relocations are not used.

FO4VR supplies:

- the verified 8192-square, two-slice DFLight comparison-shadow array;
- the paired comparison sampler;
- native DFLight constant buffer b2;
- native stereo constant buffer b8;
- native camera constant buffer b12;
- per-eye cascade projection and split data;
- the current world-volume sun direction.

The volume uses real object shadows from roofs, windows, trees, and other
DFLight casters. Terrain-only or cloud-only visibility is not substituted for
object occlusion.

## Temporal and filtering contract

Temporal resolve now occurs before spatial filtering, matching the current
OpenShaders order.

- Receiver positions are reprojected with the previous per-eye FO4VR camera.
- A history coordinate cannot leave its eye.
- Current and previous far-clear sky depth reject history.
- Depth disagreement reduces history contribution.
- Resize, invalid camera state, and large translation reset history.
- Blur and bilateral-upsample taps cannot cross the eye seam.

## D3D11 ownership

The D3D11 state guard now captures and restores the compute stage touched by
the volume:

- compute shader and class instances;
- SRV slot 0;
- sampler slot 0;
- constant-buffer slots 0 through 4;
- UAV slot 0.

The component unbinds its UAV before the 3D texture becomes a pixel-shader
resource. The guard then restores the exact prior engine state.

## OpenShaders features not copied into this independent renderer

The first implementation did not connect these inputs:

- the engine 3D density-noise texture;
- per-eye wind input;
- Skyrim altitude-density controls;
- Skyrim's separate volumetric shadow map;
- Skyrim terrain-shadow and cloud-shadow services;
- Skyrim motion-vector and prior-depth target ownership;
- Skyrim relocation IDs and descriptor layouts.

The local FO4VR Community Shaders port now supplies relevant Linear Lighting,
IBL, Skylighting, Cloud Shadows, and Native Shadows systems. These systems can
become providers when the renderer moves into that project. The current port
does not supply Exponential Height Fog, Terrain Shadows, clustered local-light
data for volume injection, or a weather-driven 3D density-noise service.

The independent FO4VR volume therefore still uses a uniform medium.

The reverted OpenShaders multiple-scattering experiment is also excluded. It
is not current source authority.

## Runtime result

Version 0.18.0 prepared and dispatched successfully:

- output: 5376 x 2880;
- scalar target: 2688 x 1440;
- froxel volume: 640 x 192 x 96;
- active volume format: `R16_FLOAT`;
- temporal history: accepted;
- runtime shader or resource failure: none in the captured log.

The visual result retained world-anchored Godrays and resembled the previous
stable implementation. It also showed two fidelity problems:

- fewer small roof holes produced visible shafts;
- directly sunlit space looked like a dense, uniform fog.

The first problem follows from the per-eye X/Y reduction from 1344 x 1440
shadow-evaluation points to 320 x 192 froxels plus broad spatial filtering.
The second follows from a uniform 600-unit extinction distance, a minimum
phase response of 0.55, fully lit fallback outside cascade coverage, and an
additive-only composite with no transmittance term.

## Original runtime validation boundary

Version 0.18.0 must verify:

1. all three new shaders compile under strict warning-as-error rules;
2. the 3D format supports typed UAV access;
3. the first volume dispatch completes;
4. Godrays remain visible and correctly colored;
5. no eye mismatch or seam appears;
6. rotation and translation remain world-stable;
7. the sun-relative stencil is absent;
8. sky and HDR output remain stable;
9. no new grain, temporal trail, or depth bleed appears;
10. frame time is acceptable at 640 x 192 x 96.
