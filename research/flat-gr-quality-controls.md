# Flat Fallout 4 Godrays Quality Controls

## Scope

This note records the local binary and source evidence for the flat Fallout 4
Godrays console controls:

- `GR Grid`
- `GR Scale`
- `GR MaxCascade`
- `GR Quality`

The analysis used these local files and tools:

- Fallout 4 `1.10.163.0` in the flat Ghidra project.
- Fallout 4 VR `1.2.72.0` in the VR Ghidra project.
- `GFSDK_GodraysLib.x64.dll`, library ABI `0x00010002`, 348160 bytes.
- The current `FO4VRGodrays` source and runtime logs.

No external web source was used.

## Main conclusion

The flat performance patch is a combined quality and workload trade. It does
not set one universal Godrays quality value.

- Ultra keeps the small GFSDK target-ray size and the high-quality upsample
  mode.
- `GR Grid 12` lowers the volume-mesh resolution from the effective Ultra
  baseline of 64.
- `GR MaxCascade 1` limits the volume renderer to one directional-shadow
  cascade instead of the flat default of two.
- `GR Scale 0.8` changes the world-distance scale supplied when GFSDK begins
  accumulation.

The main performance reductions come from the coarser volume mesh and one
cascade. Ultra target rays and upsampling hide part of the resulting quality
loss. The combination can therefore look better than the Low preset while it
costs much less than unmodified Ultra.

## Verified flat command mapping

| Control | Flat evidence | Runtime destination | Meaning |
|---|---|---|---|
| `GR Scale` | Command strings at `0x142CA10FC` through `0x142CA1120`; write at `0x140530633` | `0x146732964`; read at `0x142878CBC` | `distanceScale` argument to `GFSDK_GodraysLib_BeginAccumulation` |
| `GR Grid` | Command strings at `0x142CA1148` and `0x142CA1160`; write at `0x1405306B0` | `0x14673296C`; read at `0x14287A203` | Override for the integer GFSDK volume-mesh resolution argument |
| `GR Quality` | Command strings at `0x142CA11A0` through `0x142CA11C8`; write at `0x140530766` | `0x1438C9F08` | Selects the flat four-entry GFSDK quality table |
| `GR MaxCascade` | Command strings at `0x142CA11F8`, `0x142CA1208`, and `0x142CA1358`; write at `0x1405307F3` | `0x1438C9EDC`; reads at `0x1428790D8` and `0x142879708` | Clamps the number of directional-shadow cascades used by the volume pass |

The flat binary describes `GR Scale` as the world-scale factor and `GR Grid`
as the base Godrays grid resolution.

## Flat defaults and effective Ultra values

The flat initialization function at `0x142878490` establishes these defaults:

- GFSDK distance scale: `1.0`.
- Grid override: `0`, which selects the renderer-owned base value.
- Maximum cascades: the initialized data value is `2` at `0x1438C9EDC`.

The effective Ultra packet is:

- quality index: `3`;
- target ray size: `8.0`;
- upsample quality: `1`, the flat high-quality mode;
- effective base grid resolution: `64`;
- volume blend: `1.0`.

The flat patch changes the effective packet to this policy:

- keep quality index `3`;
- keep target ray size `8.0`;
- keep high-quality upsampling;
- set distance scale to `0.8`;
- set volume-mesh resolution to `12`;
- limit the pass to one cascade.

## Exact `RenderVolume` call

Flat function `0x142878FE0` calls
`GFSDK_GodraysLib_RenderVolume` at `0x14287A314`.

The four tuning arguments after the light descriptor are:

1. volume blend, passed as `1.0`;
2. target ray size, read from quality-table offset `+0x08`;
3. integer volume-mesh resolution;
4. shadow comparison bias, flat default bits `0x3AC49BA6`.

When `GR Grid` is zero, the game reads the renderer-owned base value from
object offset `+0x1E8`. Function `0x1428C9B00` is the accessor. The result is
divided by the active dynamic-resolution divisor before the GFSDK call. A
positive `GR Grid` value replaces the renderer-owned base before that division.

## Local GFSDK DLL confirmation

The DLL export at RVA `0x1530` forwards the integer argument to internal
function RVA `0x8BB0`.

Inside the local GFSDK DLL:

- the integer value is a cache key for an internal volume geometry object;
- it is passed to the geometry constructor at RVA `0x6210`;
- it is used as a divisor when GFSDK calculates the volume-mesh spacing;
- cached geometry is recreated or selected when this integer changes.

This proves that `GR Grid` is not the number of samples in a camera ray. It is
the native volume-mesh resolution control. A value of 12 creates a coarser and
cheaper volume mesh than 64.

## Cascade behavior

Flat function `0x142878FE0` reads the available cascade count from the shadow
owner and clamps it to `GR MaxCascade`.

The command does not only change a post-process constant. It changes how many
cascade records are assembled and sent through the volume-rendering path.

The flat default is two. The performance patch uses one. This reduces work but
also removes far-cascade information from the volume pass. It is a fidelity
trade, not a free optimization.

## FO4VR binary difference

The FO4VR binary contains no `GR Grid`, `GR Scale`, or `GR MaxCascade` command
strings. It also has no GFSDK Godrays imports. These parts of the flat pipeline
were compiled out of the VR executable.

Adding the GFSDK DLL to the game directory does not restore these console
controls. `FO4VRGodrays` owns the reconstructed GFSDK ABI and its parameter
assembly.

## Current project mapping

The project already assembles an Ultra-like offscreen GFSDK packet:

- target ray size `8.0`;
- grid resolution `64`;
- upsample quality `1`;
- two active directional-shadow cascades;
- distance scale `1.0`;
- history factor `0.98`;
- filter threshold `0.01`.

The visible shafts in version `0.17.92` do not use that GFSDK volume output.
They use the retained Sunbeams replacement shader with 24 direct samples of
the native DFLight shadow field. Therefore:

- `GR Grid 12` is not equivalent to 12 samples in this shader;
- `GR Scale 0.8` is not equivalent to shortening its ray to 80 percent;
- `GR MaxCascade 1` is not equivalent to ignoring the VR far cascade;
- changing the offscreen GFSDK descriptor cannot change the current visible
  custom shafts.

## Recommended implementation

### Immediate runtime boundary

Test version `0.17.92` before another visual change. The latest available log
is version `0.17.91`, which contained a temporary shadow-texel sampling phase.
That phase could itself produce a chess-like projected pattern. Version
`0.17.92` removes it and uses bounded transition refinement instead.

This test separates the temporary replacement-shader defect from a genuine
low-quality volume-grid defect.

### Production architecture

Keep the current world-anchored shaft shader as a verified reference and
fail-closed fallback. Continue the native GFSDK visible path as a separate
rendering backend with one context and history stream per eye.

The first visible GFSDK reference build should use the artifact-free baseline:

- quality `3`;
- target ray size `8.0`;
- grid resolution `64`;
- distance scale `1.0`;
- two cascades;
- high-quality upsampling;
- separate per-eye history transforms and targets.

This baseline is necessary to verify stereo placement, history ownership, and
world anchoring without a deliberate quality reduction.

After that baseline is correct, test the flat performance policy as one
explicit variant:

- quality `3`;
- target ray size `8.0`;
- grid resolution `12`;
- distance scale `0.8`;
- one cascade;
- high-quality upsampling.

Do not silently make this the production default. It deliberately reduces
volume geometry and far-cascade fidelity. Compare its GPU cost, grid visibility,
far-range shafts, stereo consistency, and temporal stability against the
64/two-cascade reference.

### What not to do

- Do not set the current replacement shader to 12 samples.
- Do not drop its far cascade to imitate `GR MaxCascade 1`.
- Do not map `GR Scale 0.8` to an arbitrary intensity or ray-length multiplier.
- Do not modify the active game INIs. FO4VR has no native owners for these flat
  console controls.

Those changes would copy the numbers but not the flat rendering behavior.
