# Flat Fallout 4 and FO4VR renderer order

## Scope

This note records the local Ghidra comparison that defines the correct insertion point for restored GFSDK volumetric lighting. The evidence comes from the loaded local Fallout 4 and Fallout 4 VR 1.2.72 programs. No web source is used.

## Verified flat Fallout 4 order

The flat renderer master is `FUN_142857480` at `0x142857480`.

Its late call order is:

1. `0x14285763F`: call `FUN_1428529B0`.
2. `0x142857644`: call `BSImagespaceShaderCopyParam_Constructor_or_Destructor` at `0x142855E60`.
3. `0x142857649`: call `FUN_142856B70`.
4. `0x14285764E`: call `FUN_142856FA0`.
5. `0x1428576BA`: call `FUN_14287A480`, the GFSDK `ApplyLighting` wrapper.
6. `0x1428576D2`: call the final engine callback.

`FUN_1428529B0` includes the main image-space sequence. It starts GFSDK accumulation through `FUN_1428785D0` and ends accumulation through `FUN_14287A450`. The later `FUN_14287A480` call applies the finished volumetric lighting after the normal image-space work.

The flat `FUN_14287A480` wrapper calls `GFSDK_GodraysLib_ApplyLighting` with:

- the immediate D3D11 context from thread-local renderer state;
- the engine-selected current render-target view;
- the engine-selected current depth shader-resource view;
- a complete `GFSDK_GodraysLib_PostProcessDesc`;
- the configured upsample quality;
- the configured blend factor;
- a null blend-state argument.

The engine target is selected through its logical render-target state. The call is not implemented as a replacement for the retained Sunbeams pixel shader.

## Verified FO4VR order

The FO4VR renderer master is `FUN_14284E9E0` at `0x14284E9E0`. This identity was found from the shared call graph and exact local address-library matches, then verified from its complete disassembly.

The common and VR-specific late sequence includes:

1. `0x14284EC64`: call `FUN_142846D60`.
2. `0x14284EC6E`: enqueue stereo work for the first eye through `FUN_1428BC050`.
3. `0x14284EC73`: call `FUN_14284BD00`.
4. `0x14284EC7D`: enqueue stereo work for the second eye through `FUN_1428BC050`.
5. `0x14284EC82`: call `FUN_14284D680`.
6. `0x14284EC87`: call `FUN_14284E060`.
7. `0x14284EC8F`: call `FUN_1428BBAC0`, which waits for the queued stereo work.
8. Later cleanup and the final engine callback.

The common function relationships are supported by function size, position, call order, and corresponding behavior:

- flat `FUN_1428529B0` corresponds to VR `FUN_142846D60`;
- flat `0x142855E60` corresponds to the first late VR image-space stage;
- flat `FUN_142856B70` and `FUN_142856FA0` correspond to the later VR-specific stages before the stereo-work wait.

FO4VR has no equivalent call to the flat GFSDK `ApplyLighting` wrapper between the late image-space work and the final renderer callback.

## Rejected false match

The local cross-version address CSV gives a fuzzy match from flat `FUN_14287A480` to VR `FUN_14286F350`. Ghidra decompilation rejects that claim.

VR `FUN_14286F350` is a matrix-construction helper. It does not load GFSDK, select an HDR target, or call `GFSDK_GodraysLib_ApplyLighting`. The fuzzy match must not be used as a restoration target.

This is an important control result: address-library similarity data can find candidates, but Ghidra function behavior remains the authority.

## Implementation consequence

Replacing ImageSpace 126 with GFSDK output is not equivalent to flat Fallout 4. It replaces an existing engine image-space pass and can remove sky data.

The restoration must:

1. keep the retained Sunbeams pass intact;
2. finish both plugin-owned GFSDK eye transactions;
3. wait for FO4VR's queued stereo work at the verified renderer tail;
4. require the current target to match the packed HDR contract;
5. add only the GFSDK lighting contribution;
6. preserve the engine sky and all normal scene color.

The guarded FO4VR callsite used by version 0.17.109 is `0x14284EC8F`, with target `0x1428BBAC0`.
