# Froxel fidelity and Community Shaders integration

## Scope

This report explains the visual result from FO4VR Godrays 0.18.0. It also
separates the current renderer from the complete OpenShaders volumetric-fog
pipeline and maps the useful systems in the local FO4VR Community Shaders
port.

Local source authority:

- FO4VR Godrays commit `2745311`.
- OpenShaders commit `39ecb68e`.
- The current local `fo4vr-community-shaders` source tree.
- The FO4VR Godrays runtime log from 2026-08-25 12:23 through 12:27.
- User visual feedback for 0.18.0.

No external source was used.

## Scope correction for 0.18.0

Version 0.18.0 owns a complete scalar Godray froxel path. It does not own a
complete volumetric-lighting or volumetric-fog system in the OpenShaders
Exponential Height Fog sense.

The current path contains:

- one scalar direct-sun visibility value per froxel;
- one in-place scalar prefix integration pass;
- one scalar half-resolution apply target;
- 2D temporal filtering;
- 2D bilateral filtering and upsampling;
- an additive RGB composite.

A complete participating-medium renderer also needs independent extinction,
RGB scattering, transmittance, weather density, sky and local-light inputs,
and physical scene composition. OpenShaders Exponential Height Fog has these
parts. Version 0.18.0 does not.

## Why small holes lost visible shafts

### Verified source-resolution loss

The last detailed renderer, version 0.17.121, evaluated the DFLight shadow map
at every half-resolution output pixel:

- packed scalar target: 2688 x 1440;
- per-eye scalar target: 1344 x 1440;
- 64 shadow samples along each receiver ray.

Version 0.18.0 evaluates the same shadow map in the 3D generation grid:

- packed volume: 640 x 192 x 96;
- per-eye volume: 320 x 192 x 96;
- one shadow sample per froxel and temporal phase.

At the tested 5376 x 2880 packed output, one per-eye froxel covers about:

- 8.4 full-resolution pixels in X;
- 15 full-resolution pixels in Y.

A narrow opening can fall between froxel-center rays. It then produces no
sampled visibility. Trilinear sampling cannot reconstruct data that the
generation pass did not capture.

### Filtering removes more contrast

The volume is trilinearly sampled. The scalar result then receives:

- 90-percent temporal history when history is accepted;
- a horizontal five-tap filter at offsets 0, 6, and 12 half-resolution
  pixels;
- the same five-tap filter in Y;
- a four-tap bilateral full-resolution upsample.

The depth tests protect geometry edges. They do not protect a light shaft
edge inside the same scene-depth surface. The filters can therefore soften or
remove narrow shaft contrast.

### Cascade fallback raises the unoccluded baseline

Version 0.17.121 treated a sample outside the selected cascade UV footprint
as shadowed. Version 0.17.123 changed the behavior to remove a visible
cascade-footprint stencil:

- it tries the alternate cascade;
- it resolves a sample outside both cascades as fully lit;
- it fades the atlas border toward fully lit.

Version 0.18.0 retained this behavior. It prevents a hard shadow-map border,
but it also turns missing directional-shadow coverage into direct-sun
scattering. This can fill an interior with a broad light baseline and reduce
the contrast of real openings.

The correct future design needs an explicit coverage channel. It must not use
one scalar value to mean both `unoccluded sunlight` and `no valid shadow
information`.

## Why sunlit space looks like dense fog

### The active medium is hard-coded and dense

`SunbeamsWorldVolume.cpp` currently publishes:

- maximum integration distance: the far DFLight cascade split, 3000 units in
  the captured runtime frame;
- extinction distance: 600 units;
- minimum directional phase response: 0.55;
- visibility enable: 1.0.

For a fully lit ray, the scalar integral approaches:

`phase * (1 - exp(-distance / 600))`

At 3000 units, `1 - exp(-5)` is about 0.993. The volume therefore approaches
almost its maximum scattering along a fully lit path. The phase term never
drops below 0.55. This is a strong, broad source before the final sun color
and intensity multiplication.

These values are test-renderer constants. They are not a weather-derived
participating medium.

### Density is uniform

Every valid froxel has the same extinction profile. The only spatial
variation is DFLight visibility and the simple view-to-sun phase term.

The OpenShaders native volumetric-lighting generator also uses:

- a world-space 3D density-noise texture;
- weather-controlled density contribution;
- per-eye world-space wind offset;
- altitude attenuation;
- a configurable phase function.

These inputs break the uniform veil into atmospheric structure. They also
allow weather to make clear air thin and foggy weather dense. Version 0.18.0
does not have these controls.

### The composite only adds light

The current integrated texture stores one scalar lighting value. The final
pass adds:

`scalar * GodrayColor * GodrayIntensity`

It does not attenuate the scene with volume transmittance.

OpenShaders Exponential Height Fog stores:

- RGB in-scattering;
- extinction;
- integrated RGB lighting;
- integrated transmittance.

Its front-to-back integration produces the pair needed for:

`output = scene * transmittance + inScattering`

An additive-only volume can wash out a lit space because it adds the fog
light without the matching light-loss term. Linear color handling can make
the error less obvious, but it does not repair this missing term.

### The phase function is broad

The active phase response is a linear interpolation between 0.55 and 1.0
using squared sun alignment. It adds substantial light even when the view is
not aligned with the sun.

OpenShaders Exponential Height Fog uses a Henyey-Greenstein phase function.
This provides a controlled forward-scattering lobe and a much lower response
away from the light direction when configured for forward scattering.

### There is no near fade

The active integration starts at the viewer. OpenShaders Exponential Height
Fog has a separate near fade-in distance. A near fade prevents dense
scattering from appearing attached to the headset and reduces the feeling
that the viewer is inside a bright fog card.

## What the FO4VR Community Shaders port already supplies

### Linear Lighting

The port already has an exact VLS composite replacement and a dedicated
`volumetricLightingGamma` response. This can provide correct color-space
handling for a scalar native VLS composite.

The current independent Godrays renderer uses its own composite pixel shader.
It does not automatically pass through that VLS replacement. The later
Community Shaders integration must explicitly consume the Linear Lighting
frame contract or compose the volume directly in linear HDR space.

Expected benefit:

- better energy and color response;
- less gamma-space over-brightening;
- consistent tone with the rest of the lighting pipeline.

It will not restore holes, increase shadow sampling resolution, or remove a
uniform-density baseline.

### IBL

The port has a validated dynamic environment provider and a diffuse SH
publication path. The volumetric renderer can use this data for low-frequency
sky and environment in-scattering.

Expected benefit:

- fog and atmosphere use the environment color instead of only the sunbeam
  tint;
- shaded air does not become unnaturally black;
- interior and exterior atmosphere can follow the captured environment.

IBL must be a separate low-frequency term. Adding it to the current dense,
additive scalar volume would increase the fog veil. IBL does not produce
high-frequency shafts through roof holes.

### Skylighting

The port has world-space near and far visibility probes. They already
attenuate ambient DFLight through a scoped probe binding.

Expected benefit:

- sky and IBL scattering can be reduced under roofs and inside enclosed
  spaces;
- ambient volume lighting can follow world occlusion;
- the interior atmosphere can have better spatial context.

Skylighting is useful for the ambient volume term. It cannot replace the
directional DFLight shadow map for sharp roof-hole shafts.

The current public runtime does not expose the raw probe pair as a general
volumetric provider. Integration in the same plugin needs a narrow provider
interface or an owned volumetric binding scope.

### Cloud Shadows

The port captures a private six-face R8 cloud cube and publishes it with an
opacity value for directional-light consumers.

Expected benefit:

- large exterior sun modulation;
- clouds can darken direct volumetric sunlight consistently with surfaces.

Cloud Shadows cannot represent roof, window, or object holes. It is a
large-scale multiplier on the directional term.

### Native Shadows

The port owns extended directional cascades, directional distance, cascade
blend distance, and native filter settings.

Expected benefit:

- longer valid directional-shadow coverage;
- better cascade transitions;
- source shadow quality that matches the rest of Community Shaders.

The current test already captures an 8192 x 8192 two-slice DFLight array.
Native Shadows cannot recover a hole after the 320 x 192 froxel generator has
discarded it.

### Contact Shadows

The port has a screen-space stereo contact-shadow mask. It is designed for
visible surface lighting.

It is not a valid world-space visibility function for arbitrary points along
a volumetric ray. It must not be used as the primary shaft occlusion source.

### Bloom, glare, and tonemapping

These systems can improve the final presentation after the volume is
correct. They do not repair volume geometry or density. Strong bloom can make
the current bright baseline more visible.

### Providers that are not in the FO4VR port

The current Community Shaders feature tree has no FO4VR implementation of:

- OpenShaders Exponential Height Fog;
- OpenShaders Terrain Shadows;
- OpenShaders clustered local-light data for volumetric fog;
- the OpenShaders weather-driven 3D density-noise service;
- a general volumetric-lighting provider interface.

These parts still require implementation or a FO4VR-native substitute.

## What is missing from a complete volumetric implementation

The remaining work is larger than a Godray quality adjustment.

1. A material volume:
   - RGB scattering coefficient;
   - extinction coefficient;
   - weather density;
   - height falloff;
   - optional world-anchored 3D density noise.
2. Light injection:
   - directional sunlight with DFLight visibility;
   - cloud modulation;
   - sky and IBL scattering;
   - skylighting occlusion;
   - optional local lights after a verified FO4VR clustered-light provider
     exists.
3. Physical integration:
   - accumulated RGB in-scattering;
   - accumulated transmittance;
   - near fade;
   - controlled depth distribution.
4. Physical composition:
   - scene attenuation by transmittance;
   - in-scattering addition in linear HDR;
   - fog ownership that does not double-apply native fog.
5. Volume history:
   - 3D world-position reprojection;
   - previous conservative depth;
   - disocclusion rejection;
   - history-miss supersampling.
6. Fine direct-sun detail:
   - a higher-frequency directional visibility path for small holes;
   - separation from the low-frequency atmospheric volume.
7. Runtime controls:
   - weather or cell response;
   - interior-with-sun gating;
   - quality tiers and bounded memory use;
   - telemetry and fail-closed provider gates.

## Improvement architectures

### Option 1: Increase froxel X/Y resolution

This is the smallest design change. It raises the chance that a roof hole
contains a froxel center.

Advantages:

- simple pipeline;
- no duplicate directional path;
- more detail in every volume component.

Limits:

- cost and memory increase across every Z slice;
- it still loses features smaller than one froxel;
- it does not fix uniform density, additive composition, or the OOB coverage
  ambiguity;
- matching the old 1344 x 1440 per-eye sampling in a 96-slice volume is not
  practical.

This is useful as a quality tier, not as the complete fidelity solution.

### Option 2: Hybrid high-frequency Godrays and low-frequency volume

Keep a lower-resolution 3D volume for fog, ambient light, IBL, cloud shadow,
and transmittance. Compute the direct-sun shaft term at half resolution with
the validated per-pixel DFLight raymarch.

The direct and low-frequency terms must be separated so sunlight is not
counted twice. Two valid designs are:

- exclude direct sunlight from the low-resolution volume and add the detailed
  direct-sun integration during composition;
- store a separate low-resolution direct-sun channel and replace it with a
  high-frequency residual during the apply pass.

Advantages:

- restores the detailed holes already validated in 0.17.121;
- preserves the stable 3D medium for broad atmosphere;
- avoids a prohibitively large 3D grid;
- lets the direct shaft filter use a smaller radius than ambient fog.

Limits:

- more GPU work than either path alone;
- strict ownership is required to prevent double-counting;
- the high-frequency pass still needs stable temporal sampling.

This is the best match for the current visual target.

### Option 3: Adaptive or sparse directional injection

Detect DFLight visibility discontinuities and spend more samples only in
froxels near a shadow edge.

Advantages:

- can retain one physical volume;
- concentrates work near potential shafts.

Limits:

- much more complex GPU scheduling;
- edge detection in shadow space does not guarantee projected eye-space
  coverage;
- temporal stability and stereo agreement are difficult;
- high implementation risk for the first production version.

This is a later optimization path, not the preferred first correction.

## Recommended production direction

Use a two-part renderer:

1. A complete RGBA volumetric medium derived from OpenShaders Exponential
   Height Fog concepts and connected to the existing Community Shaders
   Linear Lighting, IBL, Skylighting, Cloud Shadows, and Native Shadows
   providers.
2. A high-frequency direct-sun Godray term derived from the stable 0.17.121
   per-pixel integration.

The volume should own ambient atmosphere, extinction, transmittance, weather
density, and broad sunlight. The detailed pass should own only the sharp
directional visibility contrast through small geometry openings.

Before implementation, one architectural choice needs an explicit decision:

- replace native fog and own the complete atmospheric composition; or
- preserve native fog and add only a thin, directional Godray medium.

The first choice is the complete OpenShaders-style system. The second choice
is smaller and safer, but it cannot claim full volumetric-fog ownership.
