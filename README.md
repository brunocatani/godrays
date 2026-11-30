# FO4VR Godrays

> **Very experimental:** FO4VR Godrays hooks and patches parts of the Fallout 4 VR rendering pipeline. It may produce broken visuals, crash the game, or conflict with other graphics plugins. Keep a working mod profile available while testing.

FO4VR Godrays is a native Fallout 4 VR plugin that restores volumetric lighting: the godrays flat Fallout 4 draws and Fallout 4 VR does not.

**FO4VR Godrays is a personal mod.** The author will not release it on Nexus Mods, so do not expect it there: what is in this repository is all that is provided. It has no packaged release and no support, and you build and use it at your own risk. You may use its code in your own mods. You may not release it, or bundle it into your own mod, mod list or pack, without the author's explicit permission. See [License](#license).

The notes in [research](research/) record how the flat and VR renderers differ, where the restored pass is inserted, and what each runtime test showed. They are working notes: some describe designs that were never built, and they name files by the author's local paths.

## Requirements

- Fallout 4 VR `1.2.72.0`.
- F4SEVR `0.6.21`.

## Runtime files

```text
Documents\My Games\Fallout4VR\Mods_Config\FO4VRGodrays\FO4VRGodrays.ini    settings
Documents\My Games\Fallout4VR\F4SE\FO4VRGodrays.log                        log
```

## Building from source

There is no packaged release. The build needs Visual Studio 2022, CMake, vcpkg with `VCPKG_ROOT` set, and a CommonLibF4VR checkout whose path is passed as `COMMON_LIB_F4VR_PATH`.

```powershell
cmake --preset fast -DCOMMON_LIB_F4VR_PATH=<path to CommonLibF4VR>
cmake --build build-fast --config Release
```

To copy the plugin into a mod folder after each build, also set `POST_BUILD_COPY_PLUGIN=ON` and `COPY_PLUGIN_BASE_PATH=<mod folder>`. The tests are outside the default build:

```powershell
cmake --build build-fast --config Release --target build_tests
ctest --test-dir build-fast -C Release --output-on-failure
```

## Credits

- **NVIDIA** for Volumetric Lighting, the library flat Fallout 4 uses for its godrays and the behaviour this plugin set out to restore.
- **doodlum and the Community Shaders contributors** for [Skyrim Community Shaders](https://github.com/community-shaders/skyrim-community-shaders), **northaxosky and the contributors** of [FO4 Community Shaders](https://github.com/northaxosky/fallout4-community-shaders), and the **OpenShaders contributors**. Their open volumetric lighting and shader work is the reference this plugin was studied against.
- The **F4SE team** and the **CommonLibF4 and CommonLibF4VR maintainers**.
- The authors of MinHook, spdlog, xbyak, rapidcsv, rsm-mmio and Boost.

## License

[Personal Mod License](LICENSE): the GNU GPL v3's terms with two added rules. In short:

- You may read, build, run and change FO4VR Godrays for yourself.
- You may copy parts of its code into a different mod of your own. Those parts are then under the GNU GPL v3.
- You may not release FO4VR Godrays, a build of it or a renamed or repackaged version of it, on Nexus Mods or any other mod site, mod list, collection or pack, without the author's explicit permission.
- You may not bundle it into your own mod, mod list or pack without that permission. Name it as a requirement and link to this repository.

The license text decides; this summary does not replace it.
