# jsengine

A small cross-platform runtime for writing games and interactive apps in **JavaScript** (QuickJS-ng, ES2023)
on top of **SDL3**, with browser-compatible APIs: WebGL 2.0, Canvas 2D, Web Audio, Web Storage, file access,
keyboard / mouse / touch / pointer / gamepad events — plus native extras such as WebM video playback and
**PocketJS** UIs.

jsengine is built in one of two rendering flavours (chosen at build time):

| | **GLES build** (default) | **GPU build** (`JSENGINE_RENDER=GPU`) |
|---|---|---|
| Renders with | OpenGL ES 3.0 | SDL_GPU (Vulkan / Direct3D 12 / Metal) through [kzgpu](https://github.com/wamsoft/kzgpu) |
| Drawing API in JS | `gl` (WebGL 2.0 compatible) | `gpu` (2D: rects, textures, meshes, matrix, clip) |
| Runs pixi.js / three.js / VRM / RPG Maker MV | yes | no (they need WebGL) |
| API reference | [`manual_gles.js`](manual_gles.js) | [`manual_gpu.js`](manual_gpu.js) |

Shared by both: Canvas 2D (ThorVG, text by [glyphware](https://github.com/wamsoft/glyphware)), Web Audio
(miniaudio), input events, Web Storage, file system, `MoviePlayer`, the REPL / agent channel, and
**PocketUI** — [PocketJS](https://github.com/wamsoft/pocketjs) UI packages written in TSX/Solid, run through
[kzpocket](https://github.com/wamsoft/kzpocket). `globalThis.__RENDER__` tells scripts which flavour they run on
(`"gles"` / `"gpu"`).

Status: Windows, Linux and macOS are validated (GLES and GPU builds, all demos). Release ZIPs are built by CI
for Windows only. The Android presets exist but are not validated yet.

## Screenshots

**PocketJS UI** (PocketUI, `samples/pocket_showcase/` = Demo 14 / GPU Demo 9, and the `Tab` demo menu)

| | |
|---|---|
| ![PocketJS showcase: home](docs/images/pocketjs_showcase.png) | ![PocketJS showcase: status gauges](docs/images/pocketjs_status.png) |
| ![PocketJS showcase: settings](docs/images/pocketjs_settings.png) | ![PocketJS demo menu](docs/images/pocketjs_demo_menu.png) |

**Visual-novel screens in PocketJS** (`samples/pocket_adv/`, 1280x720)

| | |
|---|---|
| ![Message window and choices](docs/images/pocketjs_adv_choice.png) | ![Save screen](docs/images/pocketjs_adv_save.png) |

**Effects** (Demo 12: pixi.ui FancyButton + tweedle.js, ripple / toast / bounce / scene fade)

![Fancy UI showcase](docs/images/fancy_ui.png)

**Text** (Demo 3: Canvas2D text through glyphware — font families, CJK / emoji fallback, stroke / transform)

| | |
|---|---|
| ![Canvas2D text: fonts and sizes](docs/images/canvas2d_text_fonts.png) | ![Canvas2D text: multilingual](docs/images/canvas2d_text_multilingual.png) |
| ![Canvas2D text: stroke and transform](docs/images/canvas2d_text_stroke.png) | |

## Quick start (Windows)

Prerequisites: CMake 3.22+, Ninja, Visual Studio 2022 (MSVC), [vcpkg](https://vcpkg.io/) with `VCPKG_ROOT` set.
PocketUI needs nothing extra: its SDK is downloaded or built automatically — see [PocketJS](#pocketjs-ui-pocketui).

```bash
make prebuild                    # configure (preset auto-selected per OS)
make build                       # Release; make build BUILD_TYPE=Debug for Debug
make run                         # runs the demos in data/
```

```bash
# GPU build, in its own build directory
cmake --preset x64-windows -B build/x64-windows-gpu -DJSENGINE_RENDER=GPU
cmake --build build/x64-windows-gpu --config Release
build/x64-windows-gpu/Release/jsengine.exe                      # Vulkan (default)
build/x64-windows-gpu/Release/jsengine.exe -gpudriver direct3d12
```

## Linux / macOS

Same prerequisites minus MSVC (a C++17 compiler, CMake, Ninja, vcpkg with `VCPKG_ROOT`).
`make prebuild && make build && make run` works the same way (`x64-linux`, `x64-macos`, or `arm64-macos` on Apple
silicon). For the GPU build use the preset of your OS with `-B build/<preset>-gpu -DJSENGINE_RENDER=GPU`
(Vulkan on Linux, Metal on macOS).

- **macOS GLES** runs on [ANGLE](https://chromium.googlesource.com/angle/angle) (Metal backend) from vcpkg. The
  macOS presets use the overlay triplets in `cmake/vcpkg-triplets/` (everything static, ANGLE as a dylib); the
  post-build step copies `libEGL` / `libGLESv2` next to the executable and the app points SDL at them.
- **Linux GLES** uses the system EGL / GLES (Mesa). SDL_image links vcpkg's static libpng directly.
- If the window manager resizes the window (or it is maximized), the screen keeps its logical size (1280x720 by
  default, `window.resizeTo` changes it) and is scaled to fit with black bars; mouse / touch coordinates are
  mapped back to logical coordinates.
- PocketUI packages can be rebuilt with `tools/build_pocket_ui.sh <pocketjs checkout> [ui dir] [out.pkb]`.

Validated on Ubuntu 26.04 (Mesa, Intel Xe; Wayland) and macOS 15 (Intel).

## Writing a program

jsengine loads `main.js` from the data folder (default `data/`, change with `-data <dir>`) as an **ES module**
(top-level `await` works). All relative paths (`loadScript`, `fs.*`, images, fonts, audio) resolve from that folder.
Lifecycle functions must be put on `globalThis`:

```js
// main.js (GLES build)
const ctx = new Canvas2D(512, 128);
Canvas2D.loadFont("fonts/NotoSansJP-Regular.otf");
ctx.font = "32px Noto Sans JP";
ctx.fillStyle = "#fff";
ctx.fillText("こんにちは jsengine", 16, 64);

globalThis.update = (dt) => { /* dt = milliseconds since the last frame */ };
globalThis.render = () => {
    gl.clearColor(0.1, 0.1, 0.15, 1);
    gl.clear(gl.COLOR_BUFFER_BIT);
    // ... draw ctx.texture with WebGL (GLES build) or gpu.drawTexture(ctx, 16, 16) (GPU build)
};
globalThis.done = () => {};
```

- Full API: [`manual_gles.js`](manual_gles.js) / [`manual_gpu.js`](manual_gpu.js) (`manual.js` is the index).
- Browser shims (window, document, Image, fetch, XMLHttpRequest, HTMLVideoElement …) are built in
  (`src/sysinit.js`), so many browser libraries run unchanged in the GLES build (pixi.js v7, three.js r176).
- Optional game framework in `data/framework/` (scenes, input actions, assets, sound, save slots, i18n, perf HUD).

### Launch options

```bash
jsengine                       # data/main.js
jsengine -data path/to/dir     # path/to/dir/main.js
jsengine -debug | -quiet       # verbose logging | warnings and errors only
jsengine -demo N               # (bundled demos) initial demo
jsengine -repl                 # interactive REPL on stdin
jsengine -replfile <dir>       # file-channel REPL for agents (<dir>/cmd → <dir>/resp)
jsengine -sysinit <file>       # use an external browser shim instead of the built-in one (development)
jsengine -rpgmv <project>      # GLES: boot an RPG Maker MV project folder directly
jsengine -gpudriver <name>     # GPU: pick the SDL_GPU driver (vulkan / direct3d12 / metal)
```

The file-channel REPL lets an external AI agent drive jsengine end to end: evaluate JS, take screenshots with
`captureScreen("shot.png")`, write files with `fs.writeBinary`. `-repl` / `-replfile` need `JSENGINE_USE_REPL=ON`
(default).

## Demos

`data/main.js` picks the demo set for the build: **`data/main_gles.js`** or **`data/main_gpu.js`**. Both share
the images, fonts, sounds, libraries and PocketJS UIs in `data/`. In both, **Tab opens a demo menu built with
PocketJS** (`data/pocket/demo_menu.pkb`, source in `pocket/ui/demo_menu/`).

GLES demos (`data/main_gles.js`):

| Key | Demo |
|-----|------|
| **1** | Vertex-colored triangle (WASD / mouse drag / wheel alpha) with a Canvas2D HUD |
| **2** | Canvas2D shapes |
| **3** | Canvas2D text (5 pages with `[` / `]`: fonts, align/baseline, measureText, multilingual, stroke/transform) |
| **4** | Canvas2D animation |
| **5** | pixi.js v7 |
| **6** | Canvas2D drawImage / getImageData / putImageData |
| **7** | Canvas2D dirty-rect partial updates |
| **8** | three.js r176 |
| **9** | three-vrm VRM avatar |
| **0** | pixi.ui widgets |
| **-** | Framework showcase (scenes, input rebinding, BGM/SE, save slots, en/ja/zh-CN, F3 perf HUD) |
| **=** | Fancy UI showcase (tweens, effects, fade transitions) |
| **\\** | WebM video (`data/title.webm`, not in the release ZIP); Shift+\\ toggles native / HTMLVideoElement |
| **P** | PocketJS showcase (`data/pocket/showcase.pkb`) |

GPU demos (`data/main_gpu.js`): **1** shapes & images (blend modes, rotation, clipping) · **2** Canvas2D text ·
**3** Canvas2D vector animation · **4** textured wave mesh (`gpu.drawMesh`) · **5** batched sprites (↑↓ count) ·
**6** CPU-updated texture · **7** WebM video · **8** audio (BGM fade, SE, AudioGroup) · **9** PocketJS showcase.
`[` / `]` cycle, F3 toggles the help panel.

Browser reference pages for some GLES demos (`docs/demo{N}_reference.html` + `docs/demo{N}_verification.md`) run
the same drawing code in a browser for side-by-side comparison (`python -m http.server 8000` at the repo root,
then open `http://localhost:8000/docs/demoN_reference.html`).

## PocketJS UI (PocketUI)

[PocketJS](https://github.com/wamsoft/pocketjs) UIs are written in TSX with Solid, compiled to a package (`.pkb`)
and run inside jsengine by the `PocketUI` class (both builds). Text uses the same font registry as Canvas2D
(`Canvas2D.loadFont`).

```js
const ui = new PocketUI("pocket/showcase.pkb", { fonts: ["Noto Sans JP"] });
// update: ui.buttons = PocketUI.BUTTON_DOWN | ...; ui.setPointer(x, y, down); ui.tick(); ui.receive() ...
// render: ui.draw(0, 0, 2);   // 640x360 logical UI drawn at 2x, text re-rasterized at that size
```

- How to build screens: **[`docs/pocketjs_guide.md`](docs/pocketjs_guide.md)**.
- Samples: `samples/pocket_hello/` (minimal), `samples/pocket_showcase/` (a richer UI: tabs, arc gauges, sliders,
  switches, dialogs, toasts, animation), `samples/pocket_adv/` (a full set of visual-novel screens at 1280x720), plus the demo menu. `data/utils/pocket_app.js` wraps the input / message boilerplate.
- Rebuild a UI package: `tools/build_pocket_ui.ps1 -PocketJs <pocketjs checkout> -Ui <ui dir> -Out <file.pkb>`
  (Linux / macOS: `tools/build_pocket_ui.sh <pocketjs checkout> [ui dir] [out.pkb]`).
- GLES build: `ui.draw` renders through a small GLES implementation of the kzgpu mesh table and restores GL state,
  so it can be layered over WebGL / pixi.js. `{ texture: true }` also exposes the CPU-rasterized UI as `ui.data`
  and (GLES) `ui.texture`.

PocketUI is on by default (`JSENGINE_USE_POCKET=ON`). The PocketJS C SDK it needs is prepared by
[kzpocket](https://github.com/wamsoft/kzpocket) at configure time: built from source when
[bun](https://bun.sh/) and [Rust](https://rustup.rs/) (cargo) are installed, otherwise downloaded prebuilt
(Windows, Linux x64, macOS). SDKs are kept in `~/.cache/kzpocket/sdk` and shared between build folders.
`-DKZPOCKET_SDK_SOURCE=PREBUILT` (or `BUILD`) forces one way, `-DKZPOCKET_SDK_DIR=<sdk>` uses your own. If no SDK
can be prepared, configure stops; `-DJSENGINE_USE_POCKET=OFF` leaves PocketUI out.
Rebuilding a UI package (`.pkb`) always needs bun and a PocketJS checkout.

## Standalone samples

Launched with `-data samples/<name>`:

- **`samples/vrm_starter/`** (GLES) — VRM base system (**vrmkit** ESM library) with a 3D walk-around mode and a
  novel-game mode; VRMA playback. Models / motions are not in the repo — see its README.
- **`samples/anime25d/`** (GLES) — port of [Anime2.5DRig](https://github.com/852wa/Anime2.5DRig) (MIT): auto-rigged
  2.5D avatars from layered PSDs. Model PSDs are not in the repo — see its README.
- **`samples/gpu_hello/`** (GPU) — minimal tour of the `gpu` 2D API.
- **`samples/pocket_hello/`** (both) — minimal PocketJS UI; `T` switches direct drawing / CPU texture (GLES).
- **`samples/pocket_showcase/`** (both) — a richer PocketJS UI (four tabs: home, status gauges, settings with
  sliders / switches, a picture book with dialogs). The same `.pkb` is Demo 14 (GLES) / Demo 9 (GPU).
- **`samples/pocket_adv/`** (both) — the screens of a visual-novel game in PocketJS at 1280x720: title, message window
  with typewriter text / auto / skip and a quick menu, choices, backlog, save / load (18 slots, overwrite and load
  confirmations), settings (text / sound / system pages with a live preview), confirmation dialogs and toasts. The UI
  only shows and reports; `main.js` plays a small script, draws the scene under the transparent UI and keeps slots and
  settings in `localStorage`. Every action works with a gamepad, keyboard, mouse or touch.

## Build details

### CMake options

| Option | Default | |
|---|---|---|
| `JSENGINE_RENDER` | `GLES` | `GLES` or `GPU` (exclusive; use separate build folders) |
| `JSENGINE_USE_POCKET` | `ON` | PocketUI (the SDK is prepared by kzpocket) |
| `KZPOCKET_SDK_SOURCE` | `AUTO` | PocketJS C SDK: `AUTO`, `BUILD` (needs bun + cargo) or `PREBUILT` (download) |
| `KZPOCKET_SDK_DIR` | | use this PocketJS C SDK |
| `JSENGINE_USE_MOVIE_PLAYER` | `ON` | WebM playback (`MoviePlayer`, `HTMLVideoElement`) |
| `JSENGINE_USE_REPL` | `ON` | `-repl` / `-replfile` |
| `USE_LOCAL_THORVG` | `OFF` | build ThorVG from `../thorvg` instead of fetching `wtnbgo/thorvg` (branch `cmake`) |
| `KZGPU_DIR` / `KZPOCKET_DIR` / `GLYPHWARE_DIR` | `../<name>` | local checkouts; fetched from GitHub when missing |
| `POCKETJS_DIR` | `pocketjs` next to kzpocket | PocketJS source for building the SDK; fetched from GitHub when missing |

For embedding jsengine in a parent CMake project (platforms where the parent supplies SDL or `main`):

| Option | Default | |
|---|---|---|
| `JSENGINE_PLATFORM_OVERRIDE` | `OFF` | skip the default platform setup (fetching SDL, copying DLLs, …); also turns on the next two |
| `JSENGINE_SDL_PROVIDED` | same as above | the parent provides the SDL3 / SDL3_image targets |
| `JSENGINE_SKIP_DEFAULT_MAIN` | same as above | leave out `src/main.cpp` |
| `JSENGINE_SRC_PLATFORM` / `JSENGINE_DEFINES_PLATFORM` | empty | extra sources / compile definitions |

Presets: `x64-windows`, `x64-linux`, `x64-macos`, `arm64-macos`, `arm64-android`, `x64-android` (`make` picks one per OS;
override with `PRESET=<name>`).

### Dependencies

| Library | Source | Purpose |
|---------|--------|---------|
| SDL3 / SDL3_image | FetchContent | Window, input, file I/O, audio device, image loading |
| QuickJS-ng | FetchContent (pinned commit) | JavaScript engine (ES2023) |
| GLAD | Local (`glad/`) | OpenGL ES 3.0 loader (GLES build) |
| ANGLE | vcpkg (macOS only) | OpenGL ES 3.0 on Metal (macOS GLES build) |
| kzgpu | `../kzgpu` or FetchContent | SDL_GPU device, shader packs, 2D mesh renderer (GPU build) |
| ThorVG | FetchContent (`wtnbgo/thorvg`) | Canvas 2D vector rendering (text through its glyphware loader) |
| glyphware | `../glyphware` or FetchContent | Font engine for all text (Canvas2D and PocketUI) |
| FreeType / HarfBuzz | vcpkg | Rasterizing / shaping (used by glyphware) |
| kzpocket | `../kzpocket` or FetchContent | PocketJS embedding |
| PocketJS C SDK | prepared by kzpocket (built from source or downloaded) | PocketJS runtime |
| miniaudio 0.11 | Local (`src/audio/`) | Audio engine (WAV, MP3, FLAC, OGG Vorbis / Opus) |
| libvorbis / libopus / libvpx | vcpkg | Audio / video decoding |
| movie-player | FetchContent (`wamsoft/movie-player`) | WebM playback |
| zlib / libpng | vcpkg | Shared by SDL3_image and FreeType |

### Packaging / release (Windows)

```bash
make package                     # → dist/jsengine-<version>-win64.zip
make package VERSION=1.0.0
```

`tools/package_win.ps1` is the single source of truth for the release layout: `jsengine.exe`, SDL DLLs,
`README.md`, `manual*.js`, `docs/pocketjs_guide.md`, `data/` (without the large `data/title.webm`), git-tracked
`samples/` and launcher batch files. Pushing a `v*` tag runs `.github/workflows/release-win.yml`, which builds
(with the prebuilt PocketJS SDK) on `windows-latest`, packages with the same script and publishes a GitHub Release.

The version lives in the root **`VERSION`** file (`CMakeLists.txt` reads it). `make bump VERSION=x.y.z` rewrites
`VERSION` and `vcpkg.json`; then commit, `git tag vX.Y.Z`, `git push --tags`. The workflow rejects a tag that
does not match `VERSION`.

## Source layout

- `src/main.cpp`, `src/app.*` — SDL3 callback entry point, window, GL context or SDL_GPU device, frame loop.
- `src/jsengine.*` — QuickJS runtime, module loading, lifecycle calls, input event dispatch.
- `src/webgl.*` (GLES) — WebGL 2.0 binding. `src/gpu2d.*` (GPU) — `gpu` API and the kzgpu host table.
- `src/canvas2d.*` — Canvas 2D (ThorVG). `src/fonts.*` — engine-wide font registry (glyphware).
- `src/pocketui.*` — `PocketUI`. `src/gles_mesh2d.*` (GLES) — kzgpu 2D mesh table on OpenGL ES.
- `src/webaudio.*`, `src/audio/` — Web Audio. `src/video.*` — `MoviePlayer`. `src/webgamepad.*` — Gamepad API.
- `src/repl.*` — REPL. `src/sysinit.js` — built-in browser shim. `src/rpgmv_main.js` — RPG Maker MV bootstrap.
- `pocket/host/` / `pocket/host_hd/` — PocketJS host contracts, 640x360 and 1280x720 (`pocket.host.json`, generated
  `export/pocket_profile.h`). `PocketUI` tries them in order and uses the one the `.pkb` was built for.
  `pocket/ui/demo_menu/` — source of the demo menu (`data/pocket/demo_menu.pkb`); the showcase UI
  (`data/pocket/showcase.pkb`) is built from `samples/pocket_showcase/ui/`.
- `data/utils/pocket_app.js` / `pocket_menu.js` — `PocketApp` (input / message boilerplate) and `PocketMenu` (the demo menu).

## License

This project is licensed under the [MIT License](LICENSE).

### Third-Party Licenses

| Library | License | Notes |
|---------|---------|-------|
| [SDL3](https://github.com/libsdl-org/SDL) | zlib License | Window management, input, file I/O |
| [SDL3_image](https://github.com/libsdl-org/SDL_image) | zlib License | Image loading |
| [QuickJS-ng](https://github.com/quickjs-ng/quickjs) | MIT License | JavaScript engine (ES2023) |
| [GLAD](https://github.com/Dav1dde/glad) | MIT License / Public Domain | OpenGL ES 3.0 loader (bundled in glad/) |
| [miniaudio](https://miniaud.io/) | MIT-0 / Public Domain | Audio engine (bundled in src/audio/) |
| [ThorVG](https://www.thorvg.org/) | MIT License | 2D vector graphics |
| [libvorbis](https://xiph.org/vorbis/) | BSD License | Vorbis audio decoding |
| [libogg](https://xiph.org/ogg/) | BSD License | Ogg container format |
| [opusfile](https://opus-codec.org/) | BSD License | Opus audio decoding |
| [libvpx](https://www.webmproject.org/) | BSD License | VP8 / VP9 decoding |
| [pixi.js](https://pixijs.com/) v7.4.3 | MIT License | 2D renderer (bundled in data/lib/) |
| [three.js](https://threejs.org/) r176 | MIT License | 3D graphics (ESM, bundled in data/lib/) |
| [kzgpu](https://github.com/wamsoft/kzgpu) | MIT License | SDL_GPU library (GPU build) |
| [kzpocket](https://github.com/wamsoft/kzpocket) | MIT License | PocketJS embedding |
| [PocketJS](https://github.com/wamsoft/pocketjs) | MIT License | UI runtime |
| [glyphware](https://github.com/wamsoft/glyphware) | MIT License | Font engine |
| [SheenBidi](https://github.com/Tehreer/SheenBidi) | Apache-2.0 | Bidirectional text (via glyphware) |

EGL/KHR headers are provided by The Khronos Group under the Apache-2.0 License.
