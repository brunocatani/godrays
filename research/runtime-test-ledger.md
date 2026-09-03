# Runtime test ledger

## Defect definitions

### Black sky

The sky or full world becomes black in some view directions. The defect appeared when native GFSDK output replaced the retained ImageSpace 126 Sunbeams pass.

### Translation-only shaft stepping

The rays are stable under HMD rotation. They change or step when the player moves closer to or farther from them. The effect is not the old head-rotation drift.

These defects are independent.

## Relevant candidates

### 0.17.104

- GFSDK qualification ran once.
- GFSDK contexts then closed.
- The retained world-volume path stayed visible.
- Sky was stable.
- Translation-only shaft stepping remained.

Conclusion: the retained path has its own remaining depth or sampling defect.

### 0.17.105

- Repeated dual-eye GFSDK execution stayed active.
- Native final composition was disabled.
- Sky was stable.
- Translation-only shaft stepping remained.

Conclusion: repeated GFSDK execution is not the black-sky cause.

### 0.17.106

- ImageSpace 126 used current scene plus GFSDK output minus GFSDK input.
- Black sky remained.

Conclusion: basic delta composition did not correct the integration point.

### 0.17.107

- Negative delta was clamped out.
- Black sky remained.

Conclusion: GFSDK attenuation subtraction was not the only cause.

### 0.17.108

- Non-finite GFSDK input, output, and delta values were rejected.
- Black sky remained.
- Moving or stepping Godrays remained.

Conclusion: NaN or Infinity contamination was not the cause. ImageSpace substitution itself was wrong.

### 0.17.109

- Commit: `1d84ebe`.
- ImageSpace substitution removed.
- Retained Sunbeams always runs.
- Native GFSDK scattering moves to a guarded late HDR additive pass.
- Build and auto-deployment completed.
- Runtime result: pending.

Focused observations for this candidate:

1. Does the game start and reach the test location?
2. Is the sky stable in all view directions?
3. Are Godrays visible?
4. Do the rays still change when the player moves closer or farther?
5. Is there any eye mismatch?

The log decides the next path if no native addition is visible:

- `draws > 0`: the late HDR target was accepted and the additive pass ran.
- `target > 0`: no render target was bound at the selected boundary.
- `rejected > 0`: a target was bound, but its size, format, view, or sample contract was not the expected packed HDR target.
- `frame > 0`: the renderer-tail hook did not receive an exact current-epoch GFSDK frame.

### 0.17.110

- Added finite-value guards to the retained HDR shader.
- The runtime HLSL compiler rejected `isfinite()` on the hardware shadow-comparison result because warnings are errors.
- The plugin restored the availability gate and did not load the replacement shader.
- Runtime result: no Godrays.

Conclusion: this run did not test the black-sky hypothesis because the shader failed to compile.

### 0.17.111

- Replaced `isfinite()` with explicit IEEE-754 exponent checks.
- The retained shader compiled and the Godrays returned.
- Black sky remained.
- Translation-only layering remained.
- The late GFSDK compositor still had no recorded draw.

Conclusion: non-finite retained HDR output is not the source of either visible defect.

### 0.17.112

- Commit: `623be19`.
- Controlled A/B candidate.
- `bUseSunbeams` remains enabled.
- The retained stereo shader remains installed.
- The custom retained world-volume branch is hidden through its explicit constant-buffer mode field.
- The shader uses its legacy branch while the native engine effect remains enabled.
- Runtime result: pending.

Interpretation:

- If black sky and translation layering remain, the already enabled native engine path owns them.
- If both disappear, the custom retained world-volume path owns them.
- If only one disappears, the two defects have different owners.

Runtime result:

- Godrays remained visible.
- The realistic world-anchored shafts were replaced by the original rays that bend and move with HMD rotation.
- Black sky remained.

Conclusion:

- The custom world-volume branch owns the realistic world anchoring and the translation-layer artifact.
- The custom world-volume branch does not own the black sky.
- The black sky is in the common legacy or engine path that remained active.

### 0.17.113

- Commit: `ff66b65`.
- Restores the custom world-volume branch.
- Removes the broken camera-relative legacy glare from the invalid-world-contract fallback.
- If the qualified world-volume inputs are unavailable, the retained pass copies scene color without adding glare.
- Runtime result:
  - The realistic, world-anchored shafts returned.
  - The black-sky defect remained.

Conclusion:

- The camera-relative legacy fallback does not own the black sky.
- The retained world-volume branch owns the good shaft geometry.
- The remaining black sky is outside both retained glare branches.
- The fresh runtime log later recorded a successful late GFSDK HDR draw. The
  earlier lifecycle snapshots ended before rendering started and therefore
  did not prove that this path stayed inactive.

### 0.17.114

- Commit: `0a0d58d`.
- Keeps the 0.17.113 retained world-volume shader and bindings unchanged.
- Keeps the verified renderer-tail hook installed for call-boundary evidence.
- Returns before the late GFSDK path acquires the HDR target, changes D3D11
  state, binds GFSDK resources, or draws.
- Expected log evidence after rendering begins:
  - `Late GFSDK HDR composition is isolated` appears once.
  - Hook invocations increase.
  - Frame attempts and composite draws stay at zero.
- Runtime result:
  - The good world-anchored shafts remained.
  - The sky still turned black.
  - The isolation line appeared before the retained Sunbeams draw.
  - The late path returned before any HDR target access or composite draw.

Interpretation:

- The late GFSDK transfer does not own the black sky.
- The next retained-shader difference from the last stable-sky candidate is
  the source-scene sanitization added in 0.17.110 and compiled in 0.17.111.

### 0.17.115

- Commit: `9a90a78`.
- Keeps the good world-volume glare calculation and all finite guards on
  plugin-owned values.
- Restores the exact stock `ImageSpace[126]` scene-transfer shape:
  `imageColor + glare` with no conversion or cap on the source scene color.
- Keeps the 0.17.114 late GFSDK compositor isolation active.
- Runtime result:
  - The sky still turned black.

Interpretation:

- Source-scene sanitization does not own the black sky.
- The next controlled boundary is the renderer-tail wrapper itself. The
  0.17.114 and 0.17.115 hook returned before D3D11 work, but it still replaced
  an engine callsite and wrapped the original call.

### 0.17.116

- Commit: `67f93b4`.
- Keeps the good world-volume shader and stock HDR source pass-through.
- Does not prepare the late compositor.
- Does not patch the renderer-tail callsite.
- Expected log evidence:
  - `Late GFSDK renderer-tail hook is not installed` appears once.
  - The late-composite snapshot remains uninstalled and uninitialized.
- Runtime result: pending.

Interpretation:

- Stable sky isolates the defect to the wrapper or its timing effect.
- Continued black sky excludes the complete late-composite subsystem and
  makes the retained replacement draw the next isolation boundary.

### 0.17.117

- Commit: `641af84`.
- Supersedes the untested 0.17.116 boundary.
- Keeps the good DFLight world-volume shader unchanged.
- Keeps the renderer-tail callsite engine-owned.
- Removes every loader/runtime call that:
  - runs the GFSDK DLL/context probe;
  - stages the GFSDK resource probe;
  - prepares GFSDK contexts and private eye resources;
  - stages the GFSDK directional pass.
- The DFComposite observer can still reach the dormant probe function, but
  the probe is never prepared and returns before any GFSDK library or D3D11
  execution.
- Expected log evidence:
  - `GFSDK runtime execution is disabled` appears once.
  - The GFSDK context snapshot remains unattempted.
  - The GFSDK resource snapshot remains unprepared and unattempted.
  - The late-composite snapshot remains uninstalled and uninitialized.
- Runtime result:
  - The good world-anchored shafts remained.
  - The black sky disappeared completely.
  - The translation-only layering remained.

Interpretation:

- The black sky was caused by the active offscreen GFSDK transaction or its
  isolated-context interaction.
- The custom DFLight world-volume path is the stable production baseline.
- Receiver captures show that tested geometry at 100 to 600 units uses only
  about 6 to 21 of the 32 optical intervals. The interval width grows with
  distance, matching the visible translation terraces.

### 0.17.118

- Commit: `20593bd`.
- Keeps GFSDK execution disabled.
- Changes retained `ImageSpace[126]` to stock scene-copy-only output.
- Adds a plugin-owned multi-pass Godrays renderer after the retained draw.
- Raymarch:
  - half packed resolution;
  - 64 quadratic optical intervals;
  - current per-eye native camera reconstruction;
  - current two-cascade DFLight comparison-shadow sampling;
  - current phase, extinction, and glare intensity;
  - `R16_FLOAT` glare plus `R32_FLOAT` receiver-depth MRTs.
- Filtering:
  - horizontal and vertical depth-aware five-tap passes;
  - explicit packed-stereo eye-bound clamping;
  - separate plugin-owned glare ping-pong targets.
- Composite:
  - four-tap full-resolution bilateral upsample;
  - RGB-only additive write to the verified packed HDR target;
  - no scene-color read or mutation during ray integration.
- Expected runtime logs:
  - `Prepared owned Godrays pipeline` during plugin load.
  - `Issued first owned Godrays frame` after the first qualified retained draw.
- Runtime result:
  - The plugin refused to install the retained replacement and owned renderer,
    so no Godrays were visible.
  - Runtime shader preparation failed in `FO4VRGodraysOwnedBlurHPS` because
    strict compilation promoted warning X3556 (integer division by two) to
    error X3129.

Interpretation:

- The owned visual pipeline did not run. This result tests only the strict
  shader-compilation failure path, not raymarching, filtering, or composition.

### 0.17.119

- Commit: `e316d49`.
- Replaces every owned-shader integer division by two with the exact
  equivalent bit shift so strict shader compilation does not emit X3556.
- Keeps the 0.17.118 renderer design and parameters unchanged.
- Expected runtime logs:
  - `Prepared owned Godrays pipeline` during plugin load.
  - `Issued first owned Godrays frame` after the first qualified retained draw.
- Runtime result:
  - The complete owned renderer prepared and issued frames.
  - Godrays returned with a softer, more attractive appearance.
  - No eye mismatch was visible.
  - The sky remained stable and never became black.
  - The shafts remained world-anchored under HMD rotation.
  - Translation toward or away from the shafts still produced visible,
    somewhat jarring movement.

Interpretation:

- The owned raymarch, bilateral filter, and additive composite are validated.
- The remaining movement is temporal aliasing: the camera-relative optical
  sample lattice translates through narrow world-space shadow intervals.
- OpenShaders solves the equivalent instability with eye-local temporal
  history, motion reprojection, and previous-depth rejection.

### 0.17.120

- Commit: `bb8e594`.
- Adds plugin-owned, ping-pong temporal glare and receiver-depth history.
- Reprojects each eye independently through the previous verified FO4VR
  camera matrix and eye origin.
- Rejects history outside the source eye, behind the previous camera, across
  depth discontinuities, after target resize, and after large translation.
- Keeps the validated 64-sample integration, bilateral filtering, and
  additive composite unchanged.
- Runtime result:
  - The temporal shader prepared and rendered.
  - Valid 90-percent reprojected history was accepted on the second owned
    frame.
  - No new sky, stereo, anchoring, or smearing defect was reported.
  - Translation movement remained systematic: walking toward the shaft moved
    its contribution upward toward the sun; walking away moved it downward
    toward the ground.

Interpretation:

- Temporal filtering was not bypassed and is not the source of the movement.
- The directional reversal identifies the deterministic eye-relative optical
  lattice: translation advances or reverses its phase through narrow fixed
  world-space shadow intervals.

### 0.17.121

- Commit: `bc3f3c8`.
- Keeps 64 shadow samples per half-resolution pixel.
- Replaces quadratic eye-distance intervals with equal-extinction intervals,
  allocating resolution by optical contribution.
- Uses an eight-frame stratified sub-interval sequence plus per-pixel
  interleaved noise so temporal history integrates narrow shaft intervals
  without a coherent camera-relative lattice.
- Keeps the validated stereo reprojection, depth rejection, bilateral filter,
  and additive composite.
- Runtime result:
  - The Godrays became fully stable under forward and backward translation.
  - The user described the rays as visually perfect.
  - A separate stencil-like shadow silhouette remained attached to the
    viewer, especially while looking upward.

Interpretation:

- Equal-extinction stratification resolved the shaft-translation defect.
- The remaining follower is consistent with the screen-space interleaved
  sampling pattern becoming visible where sky/far-depth temporal history is
  rejected or weak.

### 0.17.122

- Commit: `8ea0bfa`.
- Keeps the validated equal-extinction intervals and eight temporal phases.
- Replaces screen-pixel interleaved noise with a pattern derived from the
  reconstructed world-space ray direction.
- This keeps spatial decorrelation aligned to the world under HMD rotation and
  independent of camera translation.
- Runtime result:
  - The sun-relative follower remained.
  - Facing the sun and looking upward made it prominent; facing away hid it.
  - Its shape was described as a border or rounded square stencil.
  - Earlier versions exposed tree silhouettes inside the same stencil.

Interpretation:

- The follower is not the screen-space stratification pattern.
- Live constants report an 8192-square DFLight atlas and exact texel scale
  `0.00012207031`.
- The owned shader explicitly returns zero visibility outside each cascade's
  UV footprint. The sun phase therefore exposes the finite atlas as a fully
  shadowed, sun-relative stencil.

### 0.17.123

- Commit: `d20d407`.
- Tries the alternate cascade when the depth-selected cascade has invalid UV
  coverage.
- Resolves samples outside both cascades as unoccluded light instead of full
  shadow.
- Fades valid cascade visibility to unoccluded light across a 16-texel atlas
  edge band so no hard footprint boundary reaches the volume integral.
- Keeps the validated equal-extinction sampling and temporal pipeline.
- Runtime result:
  - The sun-relative follower remained unchanged.

Interpretation:

- Cascade UV coverage is not the follower's source.
- The clamped phase function is also present in the older retained renderer
  that did not show this artifact, so it does not explain the owned-only
  regression.
- The owned temporal stage accepts FO4VR far-clear sky depth as a fictitious
  fixed world receiver. Reprojected sky shadow history can therefore accumulate
  as a sun-relative stencil while the viewer moves.

### 0.17.124

- Commit: `1d14467`.
- Rejects temporal history for current FO4VR sky depth.
- Rejects previous history samples whose stored receiver was sky.
- Keeps current-frame sky scattering, spatial filtering, phase response,
  stable shaft integration, and cascade coverage handling unchanged.
- Runtime result: pending.

### 0.18.0

- Commit: `2745311`.
- Replaces the superseded per-pixel 64-sample raymarch with a complete
  plugin-owned packed-stereo froxel pipeline.
- Volume generation:
  - 320 x 192 x 96 froxels per eye;
  - 640 x 192 x 96 packed stereo `R16_FLOAT` volume;
  - current verified FO4VR DFLight object-shadow array and comparison sampler;
  - current per-eye native reconstruction and cascade matrices;
  - equal-extinction Z repartition;
  - eight-phase OpenShaders-style sub-froxel sampling;
  - world-direction-stable interval stratification;
  - current Sunbeams phase response.
- Integration:
  - one compute thread owns each packed X/Y column;
  - in-place prefix integration through all 96 Z slices.
- Application:
  - receiver depth maps analytically back into equal-extinction volume Z;
  - trilinear volume lookup cannot cross the packed stereo boundary;
  - half-resolution scalar lighting and receiver depth remain separate.
- Post-processing:
  - temporal reprojection now runs before spatial blur, matching OpenShaders;
  - current and previous sky are rejected from history;
  - horizontal and vertical depth-aware blur remain eye-local;
  - full-resolution bilateral upsample;
  - FO4 Sunbeams RGB color and intensity are added into verified HDR.
- Runtime ownership:
  - D3D11 compute shader, SRV, sampler, constant-buffer, and UAV state are
    captured and restored;
  - the old 2D raymarch shader and behavior path were removed.
- Runtime result:
  - The complete volume prepared and dispatched with no logged shader or
    resource failure.
  - The runtime used a 5376 x 2880 packed output, a 2688 x 1440 scalar target,
    and a 640 x 192 x 96 `R16_FLOAT` volume.
  - Temporal history was accepted.
  - The Godrays remained world-anchored and visually resembled the previous
    stable implementation.
  - Fewer roof holes and small spaces produced visible shafts than in the
    0.17.121 per-pixel renderer.
  - Directly sunlit space appeared broadly and uniformly bright, like a dense
    fog. This reduced the visual contrast of individual shafts.

Interpretation:

- The missing holes are not a runtime failure. The DFLight source remains an
  8192 x 8192 two-slice array, but shadow evaluation moved from 1344 x 1440
  half-resolution pixels per eye to 320 x 192 froxels per eye.
- At the tested resolution, one froxel covers about 8.4 x 15 full-resolution
  pixels before temporal, separable, and bilateral filtering.
- The broad fog follows the current uniform medium and additive composite:
  far distance 3000, extinction distance 600, minimum phase response 0.55,
  fully lit no-coverage fallback, and no scene transmittance term.
- Linear Lighting and IBL integration can improve color and environmental
  response. They cannot restore discarded DFLight detail. A production
  design should separate a high-frequency direct-sun shaft term from the
  low-frequency participating medium.

### 0.18.1

- Restores a 64-sample half-resolution DFLight integration inside the active
  hybrid shader.
- Keeps the 640 x 192 x 96 broad froxel volume.
- Blends the two normalized direct-light estimates before temporal history:
  - detailed DFLight shafts: 87.5 percent;
  - broad froxel volume: 12.5 percent.
- The weighted replacement does not add two full sunlight results.
- Keeps current world-direction stratification, cascade fallback, sky-history
  rejection, stereo reprojection, bilateral filtering, and RGB composition.
- Removes the superseded froxel-only apply pixel shader.
- Build and auto-deployment result:
  - capped `custom-fast` Release build passed;
  - deployed version: 0.18.1;
  - built and deployed SHA-256:
    `821D148FA5D5824EFAF0B45D6631AE52772BF3B4C2257CB8BC05468A246A161A`.
- Expected runtime result:
  - small roof and window holes recover visible shafts;
  - broad sunlit haze is lower because coarse froxel lighting contributes
    only one eighth of the result;
  - the stable direction, translation behavior, sky handling, and stereo
    agreement remain unchanged.
- Runtime result: pending.

### 0.18.2

- Keeps the validated 0.18.1 detailed-shaft and froxel blend.
- Suppresses the direct-light result only when the integrated shadow
  visibility is between 97.0 and 99.9 percent of a fully clear ray.
- Expected effect:
  - uniformly sunlit open air no longer adds a full-screen pale veil;
  - mixed light and shadow along a receiver ray remains visible as a shaft;
  - the recovered roof and window detail remains available.
- Replaces the public project setting with:
  - section: `[Godrays]`;
  - key: `bEnableGodrays`;
  - `1`: custom renderer and internal scheduling host enabled;
  - `0`: both disabled.
- Removes `bUseSunbeams` and the stereo diagnostic overlay from the project
  policy and generated INI template.
- Updates the active production `FO4VRGodrays.ini` in place.
- Build and auto-deployment result:
  - capped `custom-fast` Release build passed;
  - deployed version: 0.18.2;
  - built and deployed SHA-256:
    `32B88B39ECD2A21FDD5FADEBFD268849F8192D96EDB968311809A7421C955141`.
- Runtime result: pending.
