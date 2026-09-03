# Native GFSDK restoration architecture

## Confirmed inputs

The restored GFSDK path now has these verified inputs:

- two independent GFSDK contexts, one for each eye;
- per-eye viewer descriptors assembled from the current stereo cameras;
- a GFSDK medium descriptor assembled from current Fallout Godrays data;
- the qualified native DFLight directional-shadow array;
- the current GFSDK directional-light and post-process packet;
- the complete packed HDR scene color and matching scene depth at the qualified DFComposite family exit.

Each eye owns these plugin resources:

- an `R11G11B10_FLOAT` input texture;
- an `R11G11B10_FLOAT` output texture and render-target view;
- an `R24G8_TYPELESS` depth texture with DSV and SRV views;
- bounded qualification readback resources.

The renderer transaction order per eye is:

1. `BeginAccumulation`.
2. `GetInternalDepth`.
3. `RenderVolume`.
4. `EndAccumulation`.
5. `ApplyLighting`.

Both eyes complete before their outputs become eligible for visible composition.

## Removed integration design

Versions 0.17.103 through 0.17.108 tried to substitute a custom GFSDK composite shader for the retained ImageSpace 126 Sunbeams shader.

That design is removed because local Ghidra evidence shows that flat Fallout 4 does not use GFSDK this way. The substitution also caused the black-sky defect in runtime tests.

The removed code included:

- ImageSpace-frame ownership checks;
- replacement of the retained Sunbeams pixel shader;
- temporary binding of GFSDK input and output textures to the retained draw;
- the old native-composite shader and its creation, binding, and fallback state.

## Version 0.17.109 design

Version 0.17.109 keeps ImageSpace 126 and the retained Sunbeams shader unchanged.

The new late compositor hooks the verified FO4VR stereo-work wait call at RVA `0x0284EC8F`. The hook first calls the original wait target at RVA `0x028BBAC0`. It then tries to acquire the GFSDK frame for the exact current depth-resource epoch.

The compositor accepts a target only when all these conditions are true:

- a render-target view is bound at the verified late renderer boundary;
- texture width is two times the per-eye GFSDK width;
- texture height equals the per-eye GFSDK height;
- mip count is one;
- array size is one;
- sample count is one;
- texture and RTV formats are `R11G11B10_FLOAT`;
- the texture has the render-target bind flag.

If a condition is false, the compositor does not draw. It records the observed target contract in the runtime log.

The pixel shader reads four plugin-owned SRVs:

- native output eye 0 at `t0`;
- native output eye 1 at `t1`;
- native input eye 0 at `t2`;
- native input eye 1 at `t3`.

It uses integer `Load` operations at exact per-eye pixel coordinates. It calculates `nativeOutput - nativeInput`, rejects non-finite values, and clamps the result to finite positive in-scattering.

The draw uses additive blending with source one and destination one. It writes RGB only. It never samples, replaces, clears, or subtracts the engine target. This property prevents the integration pass from turning the sky black.

## Runtime controls

The new runtime snapshot reports:

- hook installation and code ownership;
- D3D resource initialization;
- hook invocation count;
- frame acquisition attempts;
- completed composites;
- unavailable GFSDK frames;
- unavailable render targets;
- rejected target contracts;
- draw failures;
- the last observed target size and format;
- the last HRESULT.

The first successful draw records its epoch, packed target size, target format, and per-eye dimensions.

## Remaining runtime questions

Version 0.17.109 still needs headset validation for:

1. successful hook installation;
2. whether the bound target after the stereo-work wait is the expected packed HDR target;
3. removal of the black sky;
4. visibility and stereo consistency of the added GFSDK contribution;
5. whether the separate translation-only stepping in the retained shafts remains visible.

The black sky and the translation-only stepping are separate defects. A successful late composition can fix the first without fixing the second.
