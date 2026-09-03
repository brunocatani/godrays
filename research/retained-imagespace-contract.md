# Retained ImageSpace Sunbeams contract

## Local source authority

- Archive: `Shaders012_VR.fxp` from the local FO4VR Community Shaders port.
- Archive size: 14,171,516 bytes.
- Strict FXP parse: 3,819 shader containers and 1,982 unique containers.
- Census output: `Shaders012_VR-census.json`.
- Image-space family: `ImageSpace[126]`.

## Exact shader identity

`ImageSpace[126]` has one vertex record and one pixel record.

- Vertex record offset: `0xD4C49C`.
- Vertex DXBC offset: `0xD4C4D4`.
- Vertex size: 424 bytes.
- Pixel record offset: `0xD4C67C`.
- Pixel DXBC offset: `0xD4C6AC`.
- Pixel size: 984 bytes.
- Pixel checksum bytes: `dca6dd494f7b86061f579eec5b8650f2`.

The pixel size and checksum match the exact-identity replacement gate in
`SunbeamsStereoFix.cpp`.

## Disassembled pixel contract

The stock pixel shader declares:

- constant buffer `b2`, five vectors;
- samplers `s0` and `s1`;
- scene image `t0`;
- retained mask `t1`;
- packed screen UV input;
- one RGBA render target output.

The stock program does the following:

1. Samples the current scene color from `t0` at the current UV.
2. Constructs a ray from the pixel toward the encoded source in `b2[3]`.
3. Samples `t1` exactly 128 times at explicit level zero.
4. Counts mask samples that pass the stock equality condition.
5. Multiplies that count by `b2[4].x`, `b2[3].z`, and approximately
   `0.0015625`.
6. Adds that scalar glare contribution to all three sampled scene channels.
7. Writes alpha 1.

## Composition conclusion

The retained pass is not an additive-only glare pass. It writes the complete
scene color plus glare. The replacement shader's `imageColor + glare` output
shape is therefore correct. Changing it to glare-only would violate the stock
ImageSpace contract and would not be a justified black-sky fix.

## Runtime cross-check

The 0.17.113 exact draw captured distinct packed HDR input and output textures:

- `t0`: 5376 x 2880, `R11G11B10_FLOAT`.
- `RT0`: 5376 x 2880, `R11G11B10_FLOAT`.
- The resources do not alias.

The same log later recorded the first late GFSDK HDR composite draw. This
draw occurred after the lifecycle snapshots that showed zero invocations.
That timing correction makes the late GFSDK transfer the next controlled A/B
boundary for the black-sky defect.
