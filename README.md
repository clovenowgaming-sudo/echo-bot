# Echo (Geode)

Geode port of the Echo bot — Geode SDK **6.0.0**, Geometry Dash **2.2091**, targets **Windows**, **Android32**, **Android64**.

## Build

Locally (needs the [Geode CLI](https://docs.geode-sdk.org/getting-started/geode-cli) and SDK v6.0.0):

```sh
geode sdk update    # make sure the SDK is v6.0.0
geode build         # builds for the platform you are on (Windows -> Win64)
```

Android builds need the Android NDK, so the easiest route is GitHub Actions: push this repo and the **Build Echo** workflow (`.github/workflows/build.yml`) builds all three platforms and uploads a combined `.geode` file as an artifact.

Put the resulting `vinzgd.echo.geode` in your Geode `mods` folder (Android: install it from inside the Geode menu).

## What changed vs. the old DLL

The old Echo was a GD **2.1 (2.113)** Windows DLL using raw memory offsets, MinHook and ImGui. GD 2.2 replaced the physics loop, so that code cannot be recompiled. The core was rewritten on top of Geode hooks:

| Old Echo | Echo (Geode) |
| --- | --- |
| Offsets + MinHook + patched `PlayLayer::update` | `$modify` hooks on `GJBaseGameLayer::processCommands/handleButton/update`, `PlayLayer::resetLevel/levelComplete/onQuit` |
| Frame = variable-FPS update | Frame = 240 TPS physics tick + sub-tick index |
| ImGui window | Native Geode popup with tabs, Geode keybinds |
| Windows only | Windows + Android32 + Android64 |
| Hacks via opcode patches, built-in recorder, clickbot, hitboxes, converters | **Not ported** (see below) |

### Not ported
Opcode-patch hacks (noclip etc.), the ffmpeg internal recorder, the clickbot / audio, hitbox & trajectory drawing, spam/autoclicker, and the TASbot / OSU / zBot / MHR-binary converters. They relied on 2.1 memory layouts or Windows-only APIs and would need to be rewritten for 2.2.

## Verification status

* The sources compile cleanly against the real Geode 6.0.0 headers and the generated 2.2091 bindings for Android64, Android32 and (mingw-header approximation of) Windows.
* The macro file logic (save / load / FPS conversion / MHR import / replay injection order) has a host-side test.
* **Not run inside Geometry Dash.** Tick-exact behaviour on a real device still needs testing.
