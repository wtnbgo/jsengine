# CLAUDE.md

This file provides guidance to Claude Code (claude.ai/code) when working with code in this repository.

## Project Overview

**jsengine** is a C++17 cross-platform application using SDL3 with OpenGL ES 3.0 rendering (or, in the `JSENGINE_RENDER=GPU` build, SDL_GPU through the shared library kzgpu) and an embedded QuickJS-ng JavaScript engine (ES2023). It provides browser-compatible APIs including WebGL 2.0, Canvas 2D (ThorVG), Web Audio (miniaudio), Web Storage, File System Access, and input events. It uses the SDL3 callback-based application model (SDL_AppInit/SDL_AppIterate/SDL_AppEvent/SDL_AppQuit).

## Build System

CMake with presets + Ninja Multi-Config generator. Dependencies are managed via vcpkg (miniaudio, libvorbis, libopus, zlib, libpng, freetype, harfbuzz) and FetchContent (SDL3, SDL3_image, ThorVG, QuickJS-NG).

**Prerequisites:** vcpkg installed with `VCPKG_ROOT` environment variable set.

### Common Commands

```bash
# Configure (first time or after CMakeLists.txt changes)
make prebuild                    # auto-detects OS preset

# Build
make build                       # default: Release
make build BUILD_TYPE=Debug

# Run (Windows only via Makefile)
make run

# Clean
make clean

# Package a Windows release zip (exe + DLLs + data + README.md + manual*.js + docs/pocketjs_guide.md)
make package                     # → dist/jsengine-<version>-win64.zip
make package VERSION=1.0.0
```

The Makefile auto-selects the preset based on OS: `x64-windows`, `x64-linux`, or `x64-macos` / `arm64-macos` (by `uname -m`). Override with `PRESET=<name>`. `make run` works on Linux / macOS too (runs `build/<preset>/<type>/jsengine`).

### Packaging / Release

- `make package` (Windows) runs `tools/package_win.ps1`, which stages `jsengine.exe` + bundled `SDL3.dll` / `SDL3_image.dll` + `README.md` + `manual.js` / `manual_gles.js` / `manual_gpu.js` + `docs/pocketjs_guide.md` + `data/` (excluding the large `data/title.webm`) + `samples/` (**git-tracked files only** via `git ls-files` — ローカルに置いてある再配布不可アセット (VRM/VRMA/PSD/.rig) が混入しないため) and zips it to `dist/jsengine-<version>-win64.zip`. This script — **not** CMake `install()`/CPack — is the single source of truth for the release layout (CPack would pull in FetchContent dependencies' install rules). `dist/` is git-ignored.
- `.github/workflows/release-win.yml` runs on `v*` tag push (or manual `workflow_dispatch`): builds on `windows-latest` with the preinstalled vcpkg (manifest mode, `x64-windows-static` triplet, x-gha binary cache), configures with `-DKZPOCKET_SDK_SOURCE=PREBUILT` so the PocketJS C SDK is downloaded (no bun / Rust; PocketUI is on by default), runs the same `package_win.ps1`, uploads the zip as an artifact, and publishes a **GitHub Release**. Windows-only for now; add other platforms once each is validated on its own host. When the release layout or shipped files change, update `tools/package_win.ps1` (the script), not just docs.
- **Versioning single source of truth = root `VERSION` file** (semver). `CMakeLists.txt` reads it via `file(STRINGS VERSION ...)` into `PROJECT_VERSION` (do **not** hardcode a version there), and warns if `vcpkg.json`'s version drifts. Bump with `make bump VERSION=x.y.z` (`tools/bump_version.ps1`), which rewrites `VERSION` + `vcpkg.json` together. The release workflow asserts the pushed `v*` tag equals the `VERSION` file before building. Release flow: `make bump` → commit → `git tag vX.Y.Z` → `git push --tags`.

### Available CMake Presets

- `x64-windows` — Windows desktop (MSVC, static vcpkg linkage)
- `x64-linux` — Linux desktop
- `x64-macos` / `arm64-macos` — macOS desktop (vcpkg triplet `x64-osx` / `arm64-osx` + overlay `cmake/vcpkg-triplets/`)
- `arm64-android` / `x64-android` — Android builds (shared SDL3)

### Linux / macOS

- 実機で確認済み: Ubuntu 26.04 (Mesa Intel Xe、 GLES 3.2、 Wayland) と macOS 15 (Intel)。 GLES 版・GPU 版 (Linux は Vulkan、 macOS は Metal) とも全デモが動く。
- **macOS の GLES は ANGLE (Metal バックエンド)**: `vcpkg.json` に `angle` (feature `metal`、 `platform: osx`)。 macOS プリセットは `VCPKG_OVERLAY_TRIPLETS=cmake/vcpkg-triplets` で、 その `x64-osx.cmake` / `arm64-osx.cmake` は全部静的・angle だけ dylib にする。 **この 2 ファイルは吉里吉里Z 側の同名ファイルとバイト単位で同じにしてある** (vcpkg の ABI ハッシュが一致し、 同じ機械で作った angle のビルドをバイナリキャッシュから使い回せる。 1 文字でも変えると angle を作り直す)。 CMake は GLES 版のとき `unofficial::angle::libEGL` / `libGLESv2` (と libANGLE) の dylib を exe の隣へコピーし、 rpath に `@executable_path` を入れ、 ファイル名を `JSENGINE_ANGLE_GLES_LIB` / `JSENGINE_ANGLE_EGL_LIB` として渡す。 `app.cpp` はウィンドウを作る前に `SDL_GetBasePath()` + そのファイル名を `SDL_HINT_OPENGL_LIBRARY` / `SDL_HINT_EGL_LIBRARY` に入れる (見つからなければ警告だけ)。
- **SDL_image**: Linux / macOS では `SDLIMAGE_DEPS_SHARED` / `SDLIMAGE_PNG_SHARED` を OFF に強制する (vcpkg の libpng は静的なので dlopen できない。 `PNG_SHARED` はキャッシュに残るので FORCE が要る)。
- **GNU ld の並び順**: PocketJS のランタイム (アーカイブ) は kzpocket の `pocket_host_alloc / free / panic` を呼ぶ。 kzpocket 側でアーカイブを IMPORTED ターゲットにし `INTERFACE_LINK_LIBRARIES kzpocket` で循環させてある (Linux で未定義参照になるため)。
- ファイル名の大文字小文字に注意 (`glad/CMakeLists.txt` は以前 `CMakelists.txt` で Linux で見つからなかった)。
- `.pkb` の作り直しは `tools/build_pocket_ui.sh <pocketjs> [ui dir] [out.pkb]` (`build_pocket_ui.ps1` と同じ手順、 `@pocketjs/framework` は symlink)。
- ウィンドウマネージャがウィンドウを 1280x720 以外にしても、 描画は論理サイズのまま縦横比を保って拡大縮小して出す (`src/screen.cpp`、 下の Architecture)。 以前は Linux で縮められると描画がずれていた。

### Developer options

- `-D USE_LOCAL_THORVG=ON` — build with `../thorvg/CMakeLists.txt` (via `add_subdirectory`) instead of FetchContent. For iterating on ThorVG patches locally. Default OFF uses FetchContent (`wtnbgo/thorvg` branch `cmake`).

### Rendering backend (`JSENGINE_RENDER=GLES|GPU`)

- 描画の系統はビルド時に排他で選ぶ。 既定 `GLES` (OpenGL ES 3.0 + WebGL `gl`)。 `GPU` は SDL_GPU (Vulkan / D3D12 / Metal) で GLES を一切使わない (家庭用ゲーム機など GLES の無い機種向け)。 `cmake --preset x64-windows -B build/x64-windows-gpu -DJSENGINE_RENDER=GPU -DKZGPU_DIR=<kzgpu>` で別ビルドディレクトリに作る。
- GPU 版は SDL_GPU 共通ライブラリ **kzgpu** (github.com/wamsoft/kzgpu、 MIT。 `KZGPU_DIR` (既定 `../kzgpu`) にあれば `add_subdirectory`、 無ければ `JSENGINE_KZGPU_TAG` (既定 main) を FetchContent) を取り込む。 kzgpu / kzpocket / glyphware は「ローカルの checkout があればそれ、 無ければ GitHub」の同じ形 (glyphware の既定ブランチは master)。 kzgpu は吉里吉里Z の GPU モードから切り出したデバイス抽象 (`TVPGpu::Device`)・シェーダーパック (`.kzgs`、 オフライン変換)・2D メッシュ実行部 (`Mesh2DRenderer`)。 本体への依存は `GpuHost.h` のフック (ログ / エラー / ファイル) 経由。
- `src/gpu2d.h/.cpp` (GPU 版のみ): デバイスと `SDL_CreateGPURenderer` の SDL_Renderer を作り、 画面用オフスクリーン (RGBA8 + D32F_S8) へ描いて `SDL_RenderTexture` → `SDL_RenderPresent` で出す (吉里吉里Z の GPU 描画デバイスと同じ出し方)。 JS には WebGL の代わりに `gpu` (clear / fillRect / drawTexture / setMatrix / setClipRect / createTexture / loadTexture、 `GpuTexture.update`) を登録。 語彙は吉里吉里Z の GpuCanvas などほかの SDL_GPU 系エンジンにそろえる方針。 テクスチャは全部 premultiplied で持つ。 描画はまとめて送る (同じテクスチャ・合成の四角形は 1 項目に連結、 行列は CPU で頂点に掛け、 不透明度は頂点色 (o,o,o,o) に入れる。 テクスチャ更新・切り抜き変更・フレーム終わりで `flush_batch`、 Canvas2D は書き換え前に `gpu2d_flush()` を呼ぶ)。 `gpu.stats` で直前フレームの drawCalls / quads。 外部描画部 (PocketJS など) へは kzgpu の純 C 関数表 `kzgpu_host_api` を `gpu2d_host_api()` で渡す: gpu2d はフレーム中 `SetCurrentTarget` に画面 (行列・切り抜き込み) と「描く前に `flush_batch`」を登録し、 JS の `gpu.drawMesh` もこの表の `drawMesh2D` 経由で描く (自分で使って契約を確かめる)。
- GPU 版の各所: `app.cpp` は GL コンテキストの代わりに `gpu2d_init` (`-gpudriver <name>` を `DeviceCreateParams` に渡す)、 `render()` を `gpu2d_begin_frame/end_frame` で挟む。 `canvas2d.cpp` は GL テクスチャの代わりに Mesh2D テクスチャ (ThorVG の ARGB8888 をそのまま BGRA で送る) を持ち、 `canvas2d_gpu_texture()` で gpu2d に渡す (`canvas.texture` は null)。 `captureScreen` はオフスクリーンの ReadPixels。 `webgl.cpp` / glad はビルドしない。 `sysinit.js` は `typeof gl` を見て WebGL のシム (`getContext("webgl")` / `WebGL2RenderingContext`) を出さない (null を返す)。 `globalThis.__RENDER__` が `"gpu"` / `"gles"`。
- **PocketJS の UI (`JSENGINE_USE_POCKET`、 GLES 版・GPU 版とも、 既定 ON = 標準扱い)**: 共通の埋め込み部 **kzpocket** (`KZPOCKET_DIR`、 既定 `../kzpocket`、 無ければ GitHub wamsoft/kzpocket を FetchContent) と文字エンジン **glyphware** (`GLYPHWARE_DIR`、 同様に wamsoft/glyphware) を取り込み、 JS クラス `PocketUI` (`src/pocketui.cpp`) を出す。 PocketJS の C SDK (文字計測の口を足した fork wamsoft/pocketjs の krkrz-text-provider でビルドしたもの) が要る。 用意は kzpocket の `cmake/PocketSdk.cmake` に任せる: `KZPOCKET_SDK_SOURCE` = `AUTO` (既定。 bun と cargo があればソースから作り、 無ければ作成済みを取る) / `BUILD` / `PREBUILT` (リリースの CI)、 手元の SDK は `KZPOCKET_SDK_DIR`、 ソースは `POCKETJS_DIR` (既定は kzpocket の隣の `pocketjs`)。 置き場は `~/.cache/kzpocket/sdk` でビルドフォルダ間で共有。 用意できなければ configure が止まる (要らなければ `JSENGINE_USE_POCKET=OFF`)。 `kzpocket_sdl` (SDL_Renderer のデスクトップアプリ用) は使わないので `KZPOCKET_BUILD_SDL=OFF`。 kzpocket は jsengine の `qjs` を使う (`KZPOCKET_QUICKJS_TARGET=qjs`)。 SDL が `BUILD_SHARED_LIBS=ON` をキャッシュに残すので glyphware 取り込みの間だけ OFF にして静的にする。 ホスト契約は `pocket/host/pocket.host.json` (id `jsengine`、 640x360、 60Hz) と `pocket/host_hd/pocket.host.json` (id `jsengine-hd`、 1280x720) の 2 つ。 それぞれ `bun <pocketjs>/tools/pocket.ts host export --target pocket/host/pocket.host.json --out pocket/host/export` (host_hd も同様、 出る .rs / .json は消す) で `pocket_profile.h` を作ってコミットしてある (契約を変えたら作り直す)。 `pocket_profile.h` は中身が全部 static で名前も同じなので、 契約ごとに `src/pocketui_profile_sd.cpp` / `_hd.cpp` に分けて入れ、 `PocketUI` は .pkb をその順に起こしてみて合う契約を使う (合わない方は kzpocket が `boot failed: ... NotAdmitted` を警告で出すが無害)。 描画は kzpocket の GPU 版の描画部 (PocketGpu) を kzgpu 関数表で動かす: GPU 版は `gpu2d_host_api()` (今の gpu の描画先へ)、 GLES 版は `src/gles_mesh2d.cpp` の `gles_mesh2d_host_api()` (関数表のうちテクスチャ作成・更新・解放と drawMesh2D だけを GLES 3.0 で実装、 getDevice は NULL。 kzpocket の `PocketGpu::Usable` はこの 4 つがあれば通る。 描画先は今 bind されている FBO・ビューポート、 GL の状態 (program / VAO / buffer / texture0 / blend / scissor / depth / cull / stencil / colorMask / unpack) を保存して戻すので WebGL / pixi の状態キャッシュを壊さない。 BGRA は CPU で RGBA に並べ替え、 baseVertex はインデックスに足して送る。 ステンシル・色フィルタは無視)。 オプション `transparent: true` (と `ui.transparent`) で背景の不透明な黒を描かず下の画面に重ねる (`Gpu()->SetTransparent`、 デモメニューが使う)。 ボタン定数は `BUTTON_UP/DOWN/LEFT/RIGHT/CIRCLE/CROSS/START/SELECT/TRIANGLE/SQUARE/L/R` (値は本家 BTN と同じ、 L/R は LTRIGGER/RTRIGGER)。 オプション `texture: true` で kzpocket の CPU ラスタ (FlushFunc) も動かし、 論理サイズの RGBA を `ui.data`、 GLES 版は変わった範囲だけ送る GL テクスチャ `ui.texture` で出す (pixi などへ貼る用。 CPU ラスタは枠線や太字の再現が GPU 版の描画部より弱い)。 文字は glyphware の `kzpocket::GlyphwareTextSource` (計測・折り返し・禁則は kzpocket の `ShapedTextSource` で吉里吉里Z と共通)。 UI からの行は `{"type":...}`、 UI へ送る状態は `{"type":"state","value":...}` で包む (`connectOverlay` の形)。 サンプル `samples/pocket_hello/` (UI ソースは `ui/`、 `tools/build_pocket_ui.ps1 -PocketJs <checkout>` で `hello.pkb` を作り直す。 ui に tsconfig.json を置くと PocketJS 本体側の型検査が通らないので置かない)。 pocket.host.config.ts の `output` は小文字・数字・ハイフンだけ。 class は完全なリテラル (三項演算子の両辺もリテラル) でないとビルドで落ちる・効かない、 `rounded-full` は同じリテラルに `w-N h-N` が要る。 画面の作り方の手引きは `docs/pocketjs_guide.md` (本家 site/content/docs を元にした日本語の要約)。 マウス: `ui.setPointer(x, y, down)` (論理座標、 押していなくても毎フレーム) と `ui.scroll(dx, dy)` (ホイール、 kzpocket の `AddScroll` → 入力フレームの scroll)。 ホスト契約の capabilities に `input.pointer` / `input.scroll`、 各 UI の features にも同じものを入れる (`input.cursor` は「アナログスティックで動かす仮想カーソル」で別物。 以前はこれだけでマウスが効かなかった)。 クリックはタッチと同じ経路で、 当たりは **レイアウトの箱** で取る (ホストが押した瞬間に決める)。 そのため本家の `Modal` が閉じている間も残す画面いっぱいの外枠が全部の当たりを取ってしまう → `<Show>` で開いている間だけ置く。 focusable でない `onPress` (タブ見出し) は `createGesture` の `onTap` で受ける。 ホバーでフォーカスを移すのは UI 側で (`onFrame` + `hitFocusable`、 `onFrame` は `mount` の後か部品の中で登録しないと消される)。 JS 側の定型は `data/utils/pocket_app.js` (`PocketApp`: キー・パッド・マウス・ホイール → ボタン / ポインタ、 縦横比を保った配置、 行の JSON 解析。 タッチは最初の 1 本の指を左ボタンとして渡し、 離したらポインタを外へ出す。 1 フレーム内の押して離すも落とさない。 `rightButton` で右クリックをボタンに割り当て) と `data/utils/pocket_menu.js` (`PocketMenu`: Tab で開くデモ一覧、 UI は `pocket/ui/demo_menu/` → `data/pocket/demo_menu.pkb`)。
- 確認用サンプル: `samples/gpu_hello/` (画像とフォントは `../../data/` を借りる)。 three.js / pixi.js 等 WebGL 前提のライブラリは GPU 版では動かない (3D は将来 kzgpu 側の VRM / threepp 系描画を載せる計画)。

### Direct CMake Usage

```bash
cmake --preset x64-windows
cmake --build build/x64-windows --config Release
```

## Architecture

- `src/main.cpp` — SDL3 callback entry point. Manages the App lifecycle, delta-time calculation, and routes SDL events to App. Supports `-debug` and `-quiet` CLI flags for log level.
- `src/repl.h` / `src/repl.cpp` — **REPL (Read-Eval-Print Loop)**。 CMake オプション `JSENGINE_USE_REPL` (default ON) でビルド時に有効化。 二系統のチャネル: (a) `-repl` 指定で stdin から行入力 → JS 評価 → stdout に結果 (対話デバッグ用、 簡易メタコマンド `.help/.clear/.quit` 付き、 カッコ釣り合いで multi-line 判定)。 (b) `-replfile <dir>` 指定で `<dir>/cmd` (UTF-8 JS) を監視 → 評価 → `<dir>/resp` に `{ok,result,error}` JSON で返す (外部エージェント / AI 駆動用、 cmd.tmp → cmd / resp.tmp → resp の atomic rename プロトコル)。 ワーカースレッドが提出、 メインスレッドの `App::update` 冒頭で 1 件 drain。 評価は `JsEngine::evalForRepl(source, out)` (グローバルスコープ、 Promise なら一定回数 pending job を回しつつ解決待ち、 結果は JSON.stringify(indent=2) でテキスト化)。 外部 AI が画面を確認 / ファイルを書き出すために `captureScreen(path)` (global) と `fs.writeBinary(path, buf)` を併設。
- `src/video.h` / `src/video.cpp` — **WebM 動画再生** (`wamsoft/movie-player` + libvpx + libvorbis/libopus)。 CMake オプション `JSENGINE_USE_MOVIE_PLAYER` (default ON) で有効化、 FetchContent で movie-player を取得。 ローカル checkout を使いたい場合は `USE_LOCAL_MOVIE_PLAYER=ON` + `JSENGINE_LOCAL_MOVIE_PLAYER_PATH=<dir>` で `add_subdirectory` 経由 (krkrz の同 submodule に直接修正を入れたいとき用)。
- グローバル `MoviePlayer` クラスを公開: `new MoviePlayer("file.webm", {loop, volume, colorFormat})` / `play/pause/resume/stop/seek` / `width/height/duration/currentTime/paused/ended/loop/volume` / `data` (RGBA ArrayBuffer)。
- `colorFormat` オプションで二系統の経路を選択:
  - `"rgba"` (default): movie-player の **旧 API** (`SetOnVideoDecoded` + `DestUpdater`) を使い、 decoder の packed RGBA を host バッファに **直接書込ませる高速経路** (余計な memcpy 無し)。 `data` getter で 1 plane の ArrayBuffer。
  - `"i420"` / `"nv12"` / `"nv21"`: movie-player の **新 API** (`SetOnVideoDecodedPlanes` + `VideoFrameInfo`) を使い、 decoder native の YUV plane を生で受け取って内部に row-by-row でコピー保持 (stride 補正)。 `planes` / `getPlane(i)` で `{width,height,data}` を取得。 shader 側で YUV→RGB 変換することで GPU 負荷分散可能。 plane.width は coded (stride-padded) 幅で `videoWidth` より大きい場合あり (VP9 で 1920→1984 など)、 shader 側で UV 範囲を制限する。
- 内部の `SDLAudioSink` (IAudioSink 実装) が SDL_AudioStream へ PCM を流す (movie-player は内部 audio engine 非搭載なので host が sink を渡す設計)。 `Enqueue` は data を SDL に即コピー + param を consumed queue に積んで返却し、 decoder slot 詰まりを回避 (Android 推奨パターンと同じ)。
- `HTMLVideoElement` (sysinit.js) はネイティブ MoviePlayer のラッパとして動き、 `video.src = "..."` で内部 player 生成、 `video.play/pause/loop/volume/currentTime/videoWidth/videoHeight/data` 等をブラウザ互換で公開する (`gl.texImage2D(..., video)` も MoviePlayer と同経路でテクスチャ化、 RGBA mode 固定)。
- **getter/setter は `JS_NewCFunction` の標準 4 引数シグネチャ (ctx, this_val, argc, argv) が必須**: 3 引数版を渡すと `val` がガベージになり SEGV。
- **movie-player 側の API 構成 (上流 wamsoft/movie-player を直接修正)**: 旧 `SetOnVideoDecoded(OnVideoDecoded)` (DestUpdater 経由、 packed 専用、 高速) + 新 `SetOnVideoDecodedPlanes(OnVideoDecodedPlanes)` (VideoFrameInfo 経由、 YUV 含む全 format 対応) の **二口並存**。 同時利用は不可 (内部 callback slot を上書きするので最後に呼んだ方のみ有効)。 host は用途に応じて選ぶ。
- `data/main_gles.js` の Demo 13 (`\` キー、 Shift+\\ で native ⇄ sim 切替) が利用例。
- `src/gpu2d.h` / `src/gpu2d.cpp` (GPU 版のみ) — SDL_GPU の画面と JS の `gpu` 2D 描画 API、 外部描画部へ渡す kzgpu 関数表。 詳細は上の「Rendering backend」。
- `src/pocketui.h` / `src/pocketui.cpp` (`JSENGINE_USE_POCKET` のみ) — JS クラス `PocketUI` (kzpocket の PocketView + GlyphwareTextSource)。 詳細は上の「Rendering backend」。
- `src/gles_mesh2d.h` / `src/gles_mesh2d.cpp` (GLES 版 + `JSENGINE_USE_POCKET` のみ) — kzgpu 関数表の 2D メッシュ部分を GLES 3.0 で実装したもの。 PocketUI の GLES 版の描画に使う。
- `src/app.hpp` / `src/app.cpp` — `App` singleton class owning the SDL window, OpenGL ES context, and JsEngine. Provides `init()`, `update(delta)`, `render()`, and `handleEvent()` methods.
- `src/screen.h` / `src/screen.cpp` — **画面の論理サイズ** (既定 1280x720、 `window.resizeTo` で変わる) をウィンドウの実サイズと切り離す。 ウィンドウが違う大きさ (ウィンドウマネージャが縮めた・最大化・HiDPI) のときは縦横比を保って拡大縮小し余白は黒。 GLES 版はその間だけ論理サイズの FBO (RGBA8 + DEPTH24_STENCIL8 の renderbuffer) を「既定のフレームバッファ」にし (`screen_gles_begin_frame` / `end_frame` が app.cpp の render を挟む、 終わりに `glBlitFramebuffer` で写す。 触る状態は保存して戻す)、 同じ大きさなら直接描く。 WebGL の `bindFramebuffer(null)` は `screen_default_fbo()` に置き換え、 `getParameter(FRAMEBUFFER_BINDING)` はそれを null で返す。 `captureScreen` は論理サイズで既定のフレームバッファを読む。 GPU 版は gpu2d の画面用オフスクリーンを論理サイズで作り `screen_fit_rect` に描く (`gpu.width/height` も論理サイズ)。 マウス・ホイール・タッチの座標と移動量は `screen_window_to_logical` で論理座標に直して JS に渡す。
- `src/jsengine.hpp` / `src/jsengine.cpp` — `JsEngine` class. Manages the QuickJS runtime/context, JS file loading (via SDL_LoadFile), lifecycle calls (update/render/done), and browser-compatible input event dispatch (addEventListener/removeEventListener)。マウスは `mousedown/up/move` と並行して `pointerdown/up/move`、タッチは `touchstart/move/end/cancel` と並行して `pointerdown/move/up/cancel` をネイティブ発火 (pointerId, pointerType "mouse"/"touch", pressure, isPrimary 等)。pointerover/out/leave/enter/upoutside は未発火。
- `src/webgl.h` / `src/webgl.cpp` — WebGL 2.0 compatible bindings mapping to GLES 3.0. Registers `gl` global and `WebGL2RenderingContext`.
- `src/webaudio.h` / `src/webaudio.cpp` — Web Audio API bindings。AudioContext + AudioBufferSourceNode + GainNode + AudioBuffer + `decodeAudioData(arrayBuffer)` + **AudioGroup (jsengine 拡張)** を提供。`createBufferSource(path)` の path 引数はファイル直接ロードする jsengine 拡張で従来コードと互換。`webaudio_update(deltaMs)` を毎フレーム呼び `AudioContext.currentTime` を進めて gain ramp と再生終了の延命解除を反映 (旧 `webaudio_gc()` は互換用ラッパ)。
- `src/fonts.h` / `src/fonts.cpp` — **フォント登録 (全ビルド共通)**。 実体は glyphware (吉里吉里Z と同じフォントエンジン) の `Registry` + ファイル読み込みの `FontLoader` (キー = 解決済みパス、 バイト列は 1 回だけ読んで共有)。 名前 (alias / 拡張子なしのファイル名 / family / "family style") で引ける。 ThorVG の gw ローダーへの橋渡しは glyphware 共通のヘッダー `glyphware/TvgGwBridge.h` を使い (ほかのエンジンと同じもの)、 jsengine はキー → Face の解決 (登録から引いて別の Face を開く) だけを渡す と、 PocketUI への Face 供給を持つ。 **Face は使う側ごとに別に開く** (Face はサイズ等の状態を持ち、 ThorVG はワーカースレッドで描くので共有しない)。 Canvas2D と PocketUI のフォントはここに一本化してあり、 ThorVG に自前でフォントファイルを開かせない。
- `src/canvas2d.h` / `src/canvas2d.cpp` — Canvas 2D API bindings using ThorVG SwCanvas. Bitmap-retained mode with deferred rendering: draw ops are batched and rendered to pixel buffer on flush/texture access/getImageData. drawImage uses ThorVG Picture. Dirty rect tracking for partial GL texture upload. テキスト描画は ThorVG の **gw ローダー** (`TVG_LOADER_GW=ON`、 FT / TTF ローダーは OFF) 経由で、 シェイピング・アウトラインは jsengine のフォント登録 (`src/fonts.cpp`、 glyphware) から受ける。 合字・複雑文字・CJK・多言語フォールバックに対応。`textAlign` (left/center/right/start/end)、`textBaseline` (top/hanging/middle/alphabetic/ideographic/bottom)、`textLocale` (BCP47) をサポート。`ctx.clip()` は ThorVG の `Paint::clip(Shape*)` で実装。現在の path と transform を baked-in にした Shape を `DrawState.clipPath` に ref-counted で保持し、以降の `addPaint()` で各 paint に `Shape::duplicate()` を attach する。save/restore で clip 状態がスタッキングされる。
- `src/webgamepad.h` / `src/webgamepad.cpp` — W3C Gamepad API バインディング (SDL_Gamepad ベース)。`navigator.getGamepads()` で接続中パッドのスナップショット配列を返し、`gamepadconnected` / `gamepaddisconnected` イベントを発火する。`buttons` は W3C 標準 17 ボタン (A/B/X/Y, LB/RB, LT/RT (軸→ボタン), Back/Start, L3/R3, DPad x4, Guide)、`axes` は LX/LY/RX/RY の 4 軸。
- `src/audio/` — AudioEngine (miniaudio singleton with sound groups; `CreateGroupNode/DestroyGroupNode` for dynamic `ma_sound_group` allocation backing AudioGroup) and AudioStream (file/memory/stream decoding with SDL3 I/O; `SetGroupNode(ma_sound_group*)` で動的に出力先 group を切替可能)。Supports WAV, MP3, FLAC, and optionally OGG Vorbis/Opus.
- `glad/` — GLAD loader for OpenGL ES 3.0 (local subdirectory, built as a CMake sub-project).

## Key Technical Details

### Rendering / GL

- Renders via OpenGL ES 3.0 (not desktop GL) — use GLES-compatible API calls.
- GLAD is loaded via `SDL_GL_GetProcAddress`; do not use platform-specific GL loaders.
- SDL3 shared libraries are copied to the build output directory as a post-build step.
- On mobile platforms (iOS/Android), the window is created fullscreen; on desktop, it's resizable.
- デバッグビルドでは `KHR_debug` 拡張が利用可能な場合 `glDebugMessageCallbackKHR` を有効化し、GL エラーを同期的にログ出力する（app.cpp）。Release ビルド（`NDEBUG` 定義時）では `#ifndef NDEBUG` で無効化。

### JS runtime (QuickJS-ng)

- QuickJS-ng は `cmake/quickjs_ng.cmake` が上流の固定コミット (`JSENGINE_QUICKJS_NG_TAG`、 既定 3a50dc5 = kzpocket 同梱版と同じ) を FetchContent で取って静的ライブラリ `qjs` を作る (vcpkg はもう使わない。 vcpkg の 0.15.0 は古く、 PocketJS と一緒に入れると QuickJS が 2 つになるため)。 親プロジェクトが `qjs` を用意済みならそれを使う。 CMake target: `qjs`. ES2023 対応のため、ES6 ポリフィル (Promise, Map, Set, WeakMap 等) は不要。
- JS files are loaded from the base path (default: `data/`, changeable via `-data <path>` CLI option). All relative paths in `loadScript()` and `fs.*` APIs resolve from this base path.
- **内蔵初期化スクリプト**: `src/sysinit.js` がブラウザ環境シム (window/document/Image/HTMLVideoElement/HTMLAudioElement/XMLHttpRequest/fetch/document.fonts 等) を提供する。 CMake (`cmake/embed_js.cmake`) がビルド時に C++ ソース (`builtin_sysinit.cpp`) に unsigned char 配列として埋め込み、 `JsEngine::loadSysinit()` が `main.js` ロード前に自動評価する。 開発時は `-sysinit <path>` コマンドラインオプションで外部ファイル (例 `src/sysinit.js`) から差し替え可能 (ビルド省略可)。 アプリ側 (data/main.js 等) で `loadScript("lib/browser_shim.js")` を呼ぶ必要はもう無い (廃止済み)。
- **内蔵 RPG Maker MV ブートストラップ**: `src/rpgmv_main.js` は RPG Maker MV プロジェクト用のブート処理 (pixi.js v4 ロード、 rpg_core 系 loadScript、 GameFont 読み込み、 SceneManager 起動、 `localStorage.setPath("jsengine_rpgmv", gameTitle)` でセーブデータ分離) を内蔵する。 CMake (`cmake/embed_js.cmake`) がビルド時に C++ ソース (`builtin_rpgmv_main.cpp`) に埋め込み、 `JsEngine::loadRpgmvMain()` が ES Module として評価する。 `-rpgmv <project-path>` コマンドラインオプション指定時のみ起動され (dataPath も同時に書き換え)、 `main.js` を含まない素の RPG MV プロジェクトフォルダから直接起動可能。 使用例: `jsengine.exe -rpgmv path/to/rpgmv-project`。 ロードするスクリプトは **プロジェクト直下の `index.html` を読んで `<script src=...>` の列挙をそのまま再生する** ので、 `pixi-tilemap.js` / `pixi-picture.js` を含まない構成や、 デプロイ前に minified ファイル名に変わっている構成にも追加対応なしで動く (`main.js` / `iphone-inline-video.*` / `plugins.js` は bootstrap 側で別途扱うのでスキップ)。 `index.html` が無いときは標準構成にフォールバック。
- **本体 (C++) 側でブラウザ互換 API を追加・変更した時は、 `src/sysinit.js` の対応コードも合わせて見直すこと**: 例えば `webaudio.cpp` に AudioContext のメソッドや AudioBufferSourceNode のプロパティを追加したら、 sysinit 側で同名のシムが空オブジェクトを返していたら撤去する。 逆に C++ 側で未実装のブラウザ API を JS で求められたら sysinit にシム (no-op か簡易実装) を追加する。 この同期を怠ると「以前は sysinit のシムで動いていた」「実装したのに sysinit のダミーが優先されて効かない」が起きる。
- `data/main.js` は振り分けだけ: `__RENDER__` を見て `loadModule("main_gles.js")` か `loadModule("main_gpu.js")`。 画像・フォント・音・lib・`pocket/*.pkb`・`utils/` は data/ で共有。
- JS lifecycle: `data/main.js` は ES Module として読み込まれる（top-level await 対応）。`update(dt)` / `render()` / `done()` は `globalThis` に明示登録が必要（モジュールスコープのため）。
- ESM (ES Modules) 対応: `loadModule(path)` で ESM ファイルを読み込み、export された名前空間オブジェクトを返す。`JS_SetModuleLoaderFunc` によりモジュール間の `import` も動作する。TLA (Top-Level Await) 使用モジュールは未対応（課題）。
- `globalThis.__DEBUG__` フラグ: jsengine.cpp が `NDEBUG` の有無で `true` / `false` を JS に渡す。Demo 9 のレンダ結果ピクセル検証など、本番では出したくないログを `if (globalThis.__DEBUG__) { ... }` でガードする。
- Input events (keyboard, mouse, touch, wheel) are converted from SDL3 to browser-compatible event objects and dispatched via `addEventListener`.
- Comments in the codebase are in Japanese.
- API リファレンスは版ごとに `manual_gles.js` (GLES 版) / `manual_gpu.js` (GPU 版) に分けてある (共通の内容もそれぞれに載せる)。 `manual.js` はその案内だけ。 API を変えたら両方を直す。

### WebGL bindings (`src/webgl.cpp`)

- `qjs_get_buffer()` は TypedArray の byteOffset / byteLength を正しく処理する。
- **QuickJS の `JS_GetTypedArrayBuffer` / `JS_GetArrayBuffer` は型違いだと例外を積む**。 「TypedArray でなければ ArrayBuffer、 それも違えば Array」と順に試す所では、 失敗したら `JS_FreeValue(ctx, JS_GetException(ctx))` で捨てる (webgl / canvas2d / jsengine の fs / webaudio / gpu2d の各ヘルパーで対応済み)。 捨てないと後の無関係な呼び出しで例外が表に出る (Linux で three.js が `not a TypedArray at bufferSubData` で落ちた)。
- `uniform*v` / `uniformMatrix*fv` の GL へ渡す count は「要素 (ベクトル / 行列) の数」= 値の個数 / 成分数。 以前はバイト数 (行列は常に 1) を渡していて、 NVIDIA は通しても Mesa / ANGLE では配列でない uniform への値が無視され、 pixi の文字が別の文字のテクスチャで描かれる・three.js の光源が違うなどが出ていた。
- `delete*` (Texture / Buffer / Framebuffer ほか全部) は JS オブジェクトの `_id` を 0 にしてから消し、 0 なら何もしない。 GL の名前は使い回されるので、 消し済みのオブジェクトをもう一度 delete すると同じ名前を受け取った別のオブジェクトを消してしまう (Mesa はすぐ使い回す)。
- `qjs_get_pixels()` は `out_hold` 引数で取得した ArrayBuffer の寿命を呼出し側に渡す。`canvas.data` getter のように新規 ArrayBuffer を毎回作って返すケースで、`JS_FreeValue` を即実行するとそのバッファが解放されて `glTexImage2D` に渡したポインタが dangling になり、GPU が解放済みヒープを読んでテクスチャ端に「起動毎に色が変わる謎の点」を生む。呼出し側は GL 関数を呼び終えてから `JS_FreeValue(ctx, pixelsHold)` する。
- `uniform*v` / `uniformMatrix*fv` / `bufferData` / `bufferSubData` / `clearBuffer*v` は TypedArray/ArrayBuffer に加えて **plain JS Array** も受け付ける (`qjs_array_to_{int,uint,float}_vec` ヘルパで vector に詰め直して GL に渡す)。pixi v4 の MultiTexture sprite shader は `shader.uniforms.uSamplers = [0,1,2,...,N-1]` のように plain Array で sampler 配列をセットしてくるので、 これに対応しないと `uSamplers[]` が default 0 のまま → 全 sampler が TEXTURE0 を sampling → batched sprite の vertex `aTextureId>0` の sprite が真っ黒になる (RPG Maker MV の Title 画面で WindowLayer の FBO 経由描画後、 Castle が消える症状の根本原因だった)。
- `getParameter()` は配列型（VIEWPORT 等）を JS Array で返す。
- `getExtension()` は GLES3 標準拡張に対して機能オブジェクトを返す（VAO 拡張メソッド含む）。
- WebGL2 関数として `texStorage2D(target, levels, internalformat, w, h)` / `texStorage3D` をサポート（three.js r176 のボーンテクスチャ作成に必須）。
- WebGL 固有 enum (`UNPACK_FLIP_Y_WEBGL` 0x9240, `UNPACK_PREMULTIPLY_ALPHA_WEBGL` 0x9241, `UNPACK_COLORSPACE_CONVERSION_WEBGL` 0x9243, `BROWSER_DEFAULT_WEBGL` 0x9244) は `gl` オブジェクトに定数登録済み。 `pixelStorei` で `UNPACK_FLIP_Y_WEBGL` / `UNPACK_COLORSPACE_CONVERSION_WEBGL` は GLES3 にないので no-op。 `UNPACK_PREMULTIPLY_ALPHA_WEBGL` は `g_unpack_premultiply_alpha` に保持し、 `texImage2D` / `texSubImage2D` で source が **straight alpha** (`_ctx2d` プロパティを持たないオブジェクト = Image/ImageBitmap) の場合に CPU 側で premultiply してから `glTexImage2D` に渡す。 canvas (`_ctx2d` 持ち) は `_getRGBA` が既に premultiplied で返すので二重適用を回避する。 これがないと RPG Maker MV の `Bitmap.decode` が初回 `_createBaseTexture(this._image)` で Image を直接テクスチャ化した時、 GPU には straight のまま入って pixi の premultiplied blend (`ONE, ONE_MINUS_SRC_ALPHA`) と不整合になり、 透過 PNG の `(255,255,255,α=0)` 領域が白不透明として描画される (キャラ周囲の白枠)。
- `texImage2D` は WebGL2 の unsized internalformat (`RGBA + FLOAT` 等) を `fixInternalFormat()` で GLES3 の sized format (`RGBA32F` 等) に自動変換する。 同じく `DEPTH_COMPONENT + UNSIGNED_SHORT/UNSIGNED_INT/FLOAT` → `DEPTH_COMPONENT16/24/32F`、 `DEPTH_STENCIL + UNSIGNED_INT_24_8` → `DEPTH24_STENCIL8` 等の型推定翻訳も含む。 `texImage3D` も同様。
- **`renderbufferStorage` / `texStorage2D` / `texStorage3D` / `copyTexImage2D` (type 引数を持たない経路)** は `fixSizedFormatNoType()` で WebGL1 の unsized `DEPTH_STENCIL` / `DEPTH_COMPONENT` を `DEPTH24_STENCIL8` / `DEPTH_COMPONENT16` に翻訳する。 これがないと pixi v2 の `FilterTexture` 構築で renderbuffer が incomplete になり、 FBO 全体が incomplete → filter pass で何も描けず Map が真っ黒になる症状を踏む (pixi v4/三系は最初から sized 形式を渡すので無症状)。 2026-06-23 解決。

### Web Audio (`src/webaudio.cpp`)

- **AudioContext / AudioBufferSourceNode / GainNode / AudioBuffer / AudioGroup** を提供。
- **GainNode**: フェード対応 (`gain.value`, `setValueAtTime`, `linearRampToValueAtTime`, `exponentialRampToValueAtTime`, `cancelScheduledValues`)。`source.connect(gain).connect(ctx.destination)` のグラフに加え、**gain → gain → ... → destination の多段チェーンも対応**。source の実効ボリュームは `source.localVolume × g1.cachedValue × g2.cachedValue × …` で、上流 gain の値変更時は `JsAudioGain::inputGains` を辿って影響範囲のすべての source に再適用する (`apply_volume_to_subtree`)。**注意: GainNode のチェーンは "ソフトウェア音量倍率" であり実際の miniaudio ノードグラフではない**。実 audio 経路は `src.group` で AudioGroup に attach するか、未指定なら master endpoint 直結。
- **AudioGroup (jsengine 拡張、WebAudio に無い)**: `ctx.createGroup(parent?)` で `ma_sound_group` に対応する JS オブジェクトを返す。`source.group = grp` で attach すると、stream→group→(parent→...)→master というネイティブグラフ経路で音が流れる。`group.volume = 0..1` で `ma_sound_group_set_volume` を呼ぶ即時反映 (ramp 非対応)。フレームワーク (`Assets.bgmGroup` / `Assets.seGroup`) は BGM/SE グループ実装にこれを使う。**重要: AudioGroup は GainNode と互換ノードではないので `gain.connect(group)` は無効。グループ attach は必ず `source.group = grp` 経由**。
- **ノード寿命管理 (WebAudio 仕様準拠)**: GainNode と BufferSourceNode は、接続中/再生中の間は JS 参照が切れても GC されない。webaudio.cpp の `JsAudioGain::selfHold` / `JsAudioSource::selfHold` が `JS_DupValue` で自己 JSValue を保持する。`gain.connect()` で hold、`gain.disconnect()` で release。source は `start()` で hold、`webaudio_update` で `IsPlaying() == false` を検知して release。この寿命管理がないと、JS スコープ末尾で GC された source の finalizer が `connectedGain = nullptr` を実行してチェーンを破壊する (旧版で SE 単発再生時に master/グループ音量が効かなくなる原因だった)。
- **source 解放時の gain 連鎖解放**: `js_audio_source_finalizer` で source の `connectedGain` から自分を除外した結果 `connectedSrcs` が空になったら、 その gain の selfHold も `gain_release_keep_alive` で release する。 これは RPG Maker MV の `WebAudio._removeNodes` のように `gain.disconnect()` を呼ばずに JS 参照を null 化するだけのコードに対応するため。 spec 厳密には gain への JS 参照が残っている可能性で release すべきでないが、 selfHold が refcount を支えて GC を阻害し続けるよりは現実的妥協。 別の変数で gain への JS 参照を保持していれば refcount で生き残るので即 finalize はされない。
- `createBufferSource(path)` の path 引数はファイル直接ロードする jsengine 拡張。
- `webaudio_update(deltaMs)` を毎フレーム呼ぶ。AudioContext.currentTime を進める / gain ramp 反映 / 再生終了 source の selfHold 解放を行う。
- **WebAudio spec の表面シム (実音には反映しないが、 spec 期待コードを動かすため)**:
  - `AudioContext.resume() / suspend() / close()` は Promise を返す (`resolved_promise()` ヘルパ)。
  - `AudioContext.createPanner()` は PannerNode 互換オブジェクト (panningModel / setPosition / setOrientation / connect / disconnect 等) を返すが、 中身は全 no-op (実パン無し)。
  - `AudioBufferSourceNode.loopStart` / `loopEnd` 数値フィールド (ループ範囲指定はネイティブ未対応、 全体ループのみ)、 `playbackRate` AudioParam ダミー (value / setValueAtTime / linearRampToValueAtTime / cancelScheduledValues、 全部 no-op で実ピッチ変更無し)。
  - `source.start(when, offset)` は 2 引数で呼んでも問題ないが、 `when` と `offset` は無視される。 これらは RPG Maker MV 等の WebAudio 標準利用コードを「型エラーなしに走らせる」ためのシムで、 機能完全実装ではない。

### Canvas 2D (`src/canvas2d.cpp`, ThorVG)

- ThorVG SwCanvas でビットマップ保持型に描画。draw ops は蓄積され `flush` / texture 取得 / `getImageData` 時に ThorVG でまとめて描画される。`clearRect` / `putImageData` 等は先に蓄積分を反映してから実行。dirty rect 追跡で GL テクスチャへの部分アップロードに対応。
- テキスト描画は ThorVG の **gw ローダー** (`TVG_LOADER_GW=ON`、 FT / TTF ローダーは OFF) 経由で、 シェイピング・アウトラインは jsengine のフォント登録 (`src/fonts.cpp`、 glyphware) から受ける。 合字・複雑文字・CJK・多言語フォールバックに対応。 どのフォントにも無い文字は U+FFFD (無ければ ?) で描く (吉里吉里Z と同じ。 FT ローダーの頃は何も描かなかった)。`textAlign` (left / center / right / start / end)、`textBaseline` (top / hanging / middle / alphabetic / ideographic / bottom)、`textLocale` (BCP47) をサポート。
- テキストの座標系: ThorVG `Text` の anchor は ascender top（≒ `TextMetrics.ascent` 分だけベースラインより上）。CSS Canvas 仕様の `textBaseline` は em-square 基準なので、`ascent + descent`（hhea 由来で em より大きい）を em の比率で按分してから anchor を計算する。CSS px → ThorVG size は `* 72/96`、`TextMetrics` / `GlyphMetrics` の戻り値は CSS px と同じスケールで扱う。
- フォント解決: `Canvas2D.loadFont(path, alias?)` はフォント登録 (`fonts::load`) に入れてから、 その名前を ThorVG の `Text::load(name)` に渡す (gw ローダーは名前を「ホストキー」として橋渡し経由で登録から引く)。 gw ローダーは family / style 名を取り込むので、 `LoaderMgr::font()` の name マッチングが「ロード時 name / family / "family Style"」のいずれにも対応し、 `ctx.font = "24px Open Sans"` のような CSS 風指定がそのまま動く。`ctx.font` パーサは引用符なしの family 名でも空白を含む文字列をカンマまで取り込む。`Canvas2D.fontInfo(name)` で `{name, family, style}`、 `Canvas2D.listFonts()` で登録順の一覧。 PocketUI は `fonts` を省くと登録済みの全フォントを登録順 (= フォールバックの順) に使う。 ThorVG の wtnbgo/thorvg (branch cmake) と glyphware は吉里吉里Z と同じものを使う。 既存のビルドフォルダで `JSENGINE_GLYPHWARE_TAG` に古い既定 main がキャッシュされていると取得に失敗するので `-DJSENGINE_GLYPHWARE_TAG=master` を付けて設定し直す。
- 色の文字列は `#rgb` / `#rrggbb` / `#rrggbbaa` / `rgb()` / `rgba()` / `hsl()` / `hsla()` / 少数の色名 (`parse_color`)。 未対応の書式は黒になる。
- `ctx.getImageData()` の戻り値 `data` は CSS Canvas 仕様通り `Uint8ClampedArray` を返す。ArrayBuffer のままだと `data[i]` でのインデックスアクセスが `undefined` になり、PIXI v7 `TextMetrics.measureFont()` のような R チャネルスキャン (`if (data[i] !== 255)`) が破綻して `ascent = baseline` (本来の 1.5倍) を返し、テキスト描画位置が大きく下にずれる。
- `ctx.putImageData()` / `ctx.drawImage()` の source の `data` プロパティは TypedArray (Uint8ClampedArray) と ArrayBuffer の両方を受け付ける。`JS_GetTypedArrayBuffer` で offset / length 込みで取り出す。
- `canvas.width` / `canvas.height` の代入は CSS Canvas 仕様通り、サイズが同じでもピクセルバッファをクリアし context state (fillStyle / font / transform 等) を初期化する。PIXI.Text の updateText() は毎回 width / height を代入してから描画するので、これが守られないと前回描画の残骸が残る。

### 3rd-party JS libraries

- three.js r176 は ESM 版（`three.module.min.js` + `three.core.min.js`）を `loadModule()` で読み込み。Babel トランスパイル不要。
- pixi.js v7.4.3 動作確認済み (UMD 版、 `data/lib/pixi.min.js`)。 ブラウザシム (旧 `data/lib/browser_shim.js` + `polyfill.js`) は jsengine 本体に内蔵 (`src/sysinit.js`) になったので明示 loadScript は不要。 pixi.js v8 は ESM+TLA で読み込み可能だがバッチレンダラーのジオメトリ更新に問題あり (課題)。
- pixi.js v4.5.4（RPG Maker MV）は `test/` で作業中。OES_vertex_array_object 拡張マッピング、CanvasRenderingContext2D シム等を追加済み。
- pixi.ui v1.2.4 は `(PIXI×8, typedSignals, tweedle_js)` を期待する IIFE 形式なので、依存の最小シム `data/lib/pixi-ui-deps-shim.js` を loadScript 順で読み込む。**tweedle は時間ベースの本物最小実装**に置き換え済 (Tween / Group / Easing — Linear/Quadratic/Cubic/Quartic/Sinusoidal/Exponential/Back/Elastic 一通り、`Group.shared` シングルトン、chain / delay / repeat / yoyo / onStart/Update/Complete/Stop 対応)。ホスト側で毎フレーム `tweedle_js.Group.shared.update()` を呼ぶこと (Demo 11/12 がやっている)。これにより FancyButton の `animations.hover/pressed` が補間されるようになり、`framework/scene_manager.js` の `replaceWithFade / pushWithFade` と `framework/ui_effects.js` の flash/ripple/bounce/toast が動く。

### 内蔵 sysinit.js (ブラウザ API シム)

`src/sysinit.js` が jsengine バイナリに埋め込まれ、 `main.js` ロード前に自動評価される (旧 `data/lib/browser_shim.js` + `polyfill.js` をマージしたもの)。

- `HTMLCanvasElement` (`getContext("2d")` で Canvas2D、`"webgl"` / `"webgl2"` でグローバル `gl` を返す)、`Image`、`HTMLVideoElement` / `HTMLAudioElement` / `window.Audio`、`document` (`createElement` で canvas/video/audio/img/汎用、 `document.fonts` の CSS Font Loading API ダミー、 `body`/`head`/`documentElement` の clientWidth/Height)、`window` (innerWidth/outerWidth/scrollX/alert/focus/blur/open 等)、`location` (search/hash/host/origin)、`screen`、`XMLHttpRequest` (`responseType="arraybuffer"` は `fs.readBinary` 使用、 `decodeURI` でパス補正)、`fetch`、`Event` / `CustomEvent` / `URL`、`Object.getOwnPropertyDescriptors` ポリフィル、`webkitAudioContext` エイリアスを提供。
- `Image.prototype.src` setter は内部で同期的に画像をロードしたいが、自身が後段で `globalThis.createImageBitmap` を Promise を返すラッパーに上書きする (Blob / ArrayBuffer 対応のため)。setter は thenable を検出して `awaitPromise` でアンラップしてから `_data` / `width` / `height` を埋める。
- pixi v7 EventSystem 対応:
  1. `pointerdown` / `up` / `move` / `cancel` は C++ 側でネイティブ発火するようになったため shim 側のマッピングは廃止。`pointerover` / `pointerout` / `pointerupoutside` / `pointerleave` / `pointerenter` / `gotpointercapture` / `lostpointercapture` の登録は shim 側で no-op として吸収する。
  2. `MouseEvent[Symbol.hasInstance]` を上書きし「`clientX` / `button` を持つ object」を MouseEvent と判定させて pixi の `normalizeToPointerData` が `pointerId` / `pointerType` 等を補えるようにする (ネイティブ pointer event は既に埋めているが、touch のみ flow に乗る pixi v8 等の互換性のため残置)。
  3. event オブジェクトに `preventDefault` / `stopPropagation` / `stopImmediatePropagation` / `composedPath` を no-op として生やす。
  4. `event.target` に最初に pointer 登録した canvas を埋め、pixi の `onPointerUp` 内 `e !== this.domElement` 判定で pointerup が pointerupoutside にすり替わるのを防ぐ（Button.onPress を発火させるために必須）。

### JS フレームワーク (`data/framework/`)

ゲーム開発の boilerplate を減らすための薄い土台一式。loadScript で読み込まれ globalThis に公開される (ESM ではない)。Demo 11 が最初の利用例。

- `data/framework/scene_manager.js` — Cocos2d Director 風シーン管理。`class Scene` + `SceneManager.push/pop/replace/clear/count/top`。スタックベース、`pauseBelow`/`hideBelow` オプションで下位シーンの更新/描画を止められる。`SceneManager.update(dt)`/`render()`/`handleEvent(e)` を毎フレーム呼ぶ前提。`count()` はスタック深さ (leak 監視で PerfHud に表示等)。`clear()` は Demo 切替時に呼んで全シーンの `exit()` を走らせる (I18n.offChange / removeEventListener 等のリスナー解除を確実にする)。**フェード遷移**: `SceneManager.transitionTarget = sceneRoot` をセットしておくと `replaceWithFade(scene, {duration, args, sceneOpts})` / `pushWithFade(...)` で target の alpha を 1→0→1 補間しつつ replace/push を挟む。Promise を返すので `await` で完了待ち可能、`isTransitioning()` でロック中判定 (ボタン連打防止)。tweedle_js が無ければ即時遷移にフォールバック。
- `data/framework/input_action.js` — Unity InputAction 風入力抽象化。`Input.bind("jump", ["Space", "Gamepad:A"])` → `Input.isPressed("jump")` / `isJustPressed` / `isJustReleased` / `getValue`。キー (`KeyboardEvent.code`)、マウス (`Mouse:Left`)、ゲームパッド (`Gamepad:A`〜`Guide`、`Gamepad:LeftStickUp` 等半軸ボタン化、`Gamepad:LeftStickX` 等軸そのまま) を統合。`Input.update()` を毎フレーム呼んで状態確定。**キーバインド設定 UI 用**に `Input.captureNext({cancelOnEsc, timeoutMs}) → Promise<sourceString|null>` (次の入力 1 回をキャプチャ)、`captureCancel()`、`snapshotBindings()` / `restoreBindings(snap)`、`serialize()` / `deserialize(obj)` (JSON-safe な保存/復元) を提供。キャプチャは「キャプチャ開始時点で既に押されているキー」は一旦離して再プレスしないと捕まらない (rebind 入口の Enter 等が即座に再キャプチャされるのを防ぐため)。
- `data/framework/assets_ext.js` — `Assets.preloadAudio({alias: path})` で MP3/WAV/OGG/FLAC/Opus を fetch+decodeAudioData する自前プリローダ (PIXI v7 の URL リゾルバはブラウザ標準 URL コンストラクタ依存で jsengine の URL シムと非互換のため、音声は PIXI.Assets を経由しない)。フォントは PIXI.Assets の LoadParser として `Canvas2D.loadFont` を呼び family 名を返す。`Assets.audioContext` / `Assets.bgmGroup` / `Assets.seGroup` を公開し、出力グラフは `source → (bgmGroup or seGroup) → ctx master → destination`。master 音量は `Assets.audioContext.masterVolume` で制御 (AudioEngine の master を直接操作)。`Assets.play(alias, opts)` で即時再生ヘルパー (opts.group, opts.volume, opts.loop)、`Assets.getAudio(alias)` で AudioBuffer 取得。`Assets.unloadAudio(alias)` / `unloadAllAudio()` で AudioBuffer キャッシュを破棄 (Demo 切替時のメモリ削減用)、`Assets.audioBufferCount()` / `listAudioAliases()` で leak 監視用カウントを取得可能。
- `data/framework/sound_manager.js` — BGM クロスフェード / ダッキング / SE 単発再生のヘルパー。`SoundManager.playBgm(alias, {fadeIn, volume})` で同 alias は no-op、別 alias ならクロスフェード。`stopBgm(fadeOut)` / `pauseBgm(level, dur)` / `resumeBgm(dur)` でダッキング。BGM は `Assets.bgmGroup` に attach、フェード用の localGain は `currentBgm` で参照保持。`playSe(alias, opts)` は `Assets.seGroup` に attach するだけ (webaudio.cpp の selfHold で再生中は GC されないので JS 側で参照保持不要)。`tick()` は AudioGroup ベース化で不要になったが互換のため no-op stub を残してある。
- `data/framework/save_data.js` — localStorage 上のセーブスロット管理。`SaveData.init({namespace, slots, schemaVersion, migrate})` で初期化、`save(slot, data, {label})` / `load(slot)` / `delete(slot)` / `list()` / `info(slot)` を提供。`latestSlot()` / `loadLatest()` で「Continue」用の最後にセーブされた slot を取得。`quickSave/Load/Info/Delete` で slot とは独立した quick save。`schemaVersion` が変わったら `migrate(data, fromVer, toVer)` コールバックを呼び、null 返却で「読み込めないセーブ」扱い。キー設計は `{namespace}:slot:{n}` / `{namespace}:quick` / `{namespace}:meta` (envelope に version/savedAt/label/data を保持)。
- `data/framework/i18n.js` — 文字列辞書 + ロケール切替。`I18n.init({defaultLocale, fallbackLocale, locales, persistKey, autoRestore})` で初期化、`addLocale(locale, dict)` で後から辞書追加可能。`I18n.t(key, params?)` で文字列取得 (`{name}` プレースホルダを params.name で置換)。`setLocale/getLocale/getAvailable`。`onChange(cb)/offChange(cb)` で locale 変更通知。Demo 11 は `data/i18n/demo11_{en,ja,zh-CN}.json` を `fs.readText + JSON.parse` で同期ロードし `I18n.init()` に渡す。各シーンは `_i18nKey`/`_i18nParams` を PIXI.Text にマークし、`refreshI18nTexts(container)` で一括更新。動的 params (Continue with score 等) は scene の `_i18nListener` 内で params を再計算してから refresh。
- `data/framework/ui_effects.js` — tweedle ベースの汎用 UI 演出ヘルパー。`UIEffects.flash(container, opts)` (色塗りつぶし→フェードアウト)、`ripple(container, x, y, opts)` (Material 風タップ波紋)、`bounce(target, opts)` (scale ばね、`target.scale` を `downScale → upScale` で chain)、`toast(parent, message, opts)` (下からスライドイン + 自動フェードアウト)。完了時に自動 destroy。`tweedle_js.Group.shared.update()` がホスト側で毎フレーム呼ばれることが前提。
- `data/framework/perf_hud.js` — 常駐 HUD で FPS / フレーム時間 / draw call を表示。`PerfHud.init({instrumentGL, hotkey})` で 1 度初期化 (gl.drawArrays/Elements 系をモンキーパッチして draw call カウント、デフォルトホットキーは F3)。F3 で OFF / Minimal (FPS のみ) / Full (FPS + ms + draw + カスタム行) を循環。`PerfHud.update(deltaMs)` を毎フレーム呼んで FPS と ms 平均を計算、`PerfHud.refresh()` でオーバーレイの可視性とテキストを反映。`attachPixi(parent)` で PIXI.Text を追加 (`zIndex=9999` + 毎フレーム `setChildIndex(...)` で最上位を維持)、`PerfHud.set(label, value)` でデモ固有のカスタム行を追加可能。PIXI を使わないデモは `PerfHud.text()` の戻り値を Canvas2D で描画する形でも使える。

### Demos / 検証ツール

- デモは `data/main_gles.js` (GLES 版、 Demo 1〜14) と `data/main_gpu.js` (GPU 版、 Demo 1〜9: 図形と画像 / Canvas2D 文字 / Canvas2D 図形 / drawMesh / まとめ描画のスプライト / CPU テクスチャ / 動画 / 音 / PocketJS。 REPL フック `globalThis.__demo` (demo / switchDemo / DEMOS))。 両方とも Tab で PocketJS のデモメニュー (`PocketMenu`、 REPL からは `PocketMenu.open()` / `PocketMenu.select(id)`) を開く。 メニューを開いている間は各デモのキー処理を止める (`PocketMenu.isOpen()`)。
- Demo 14 (GLES、 `P` キー) / GPU 版 Demo 9: PocketJS ショーケース (`data/pocket/showcase.pkb`、 UI ソースは `samples/pocket_showcase/ui/`)。 UI から `{type:"se"}` で効果音、 `{type:"volume"}` でマスター音量。
- Demo 1 に Canvas2D ベースの HUD オーバーレイ（操作説明・デモ一覧・システム情報）を表示。
- Demo 3: Canvas2D テキスト機能の総合検証サンプル。1280×720 全画面 5 ページ（`[` / `]` で切替）。Page1=font family/size, Page2=textAlign/textBaseline, Page3=measureText 可視化, Page4=多言語+textLocale, Page5=stroke/transform/getImageData。`docs/demo3_text_verification.md` に期待挙動、`docs/demo3_reference.html` にブラウザ参照ページ。
- Demo 9: three-vrm v3 による VRM アバター表示。GLTFLoader.parse でバイナリ VRM パース、MToon シェーダー + SkinnedMesh によるフルカラー描画動作。
- Demo 10: pixi.ui v1.2.4 ウィジェットショーケース（Button / CheckBox / Slider / ProgressBar / ScrollBox）。
- Demo 12 (`=` キー): **派手 UI ショーケース**。pixi.ui FancyButton + 本物 tweedle.js + UIEffects + SceneManager.replaceWithFade を実演。MainScene と SettingsScene を fade トランジションで往復、4 つの FancyButton (hover で 1.05x scale、press で 0.93x scale)、Tap ボタンに ripple + flash、Bounce ボタンに UIEffects.bounce、Show toast でスライドイン Toast、自動アニメする ProgressBar、流れる斜線背景。実体は `data/demos/demo12_flashy_ui.js`。
- Demo 11 (`-` キー): SceneManager / Input / Assets / SoundManager / SaveData / I18n / PerfHud を組み合わせた**フレームワーク事例**。F3 で FPS / ms / draw call の HUD を on/off。Boot (Assets ロード) → Title → Menu → Settings / Game → Pause → SaveLoad / Keybind の遷移サンプル。RPG メニュー型 UI、push/pop/replace の使い分け実演、Settings で Master/BGM/SE 3 スライダー + Language 切替 (en/ja/zh-CN) + Keybindings サブ画面、Game でアクション抽象化 (キーボード/Gamepad)、Pause で `pauseBelow` モーダル + BGM ダッキング、Pause → Save → SaveLoadScene で 3 スロット選択、Menu の Continue/Load で復帰 (`SaveData.loadLatest()`)、Settings → Keybindings で `Input.captureNext()` ベースのリバインド (Enter=REPLACE / Backspace=ADD / Delete=remove last / Reset to Defaults)。Language 切替時は `I18n.onChange` でシーン内全 PIXI.Text を一括翻訳更新。永続化キー: 音量は `localStorage["demo11_volumes"]` (master/bgm/se 各 0..1)、バインドは `localStorage["demo11_keybinds"]` (`Input.serialize()`)、locale は `localStorage["demo11_locale"]`、セーブデータは `localStorage["demo11:slot:N"]` + `demo11:meta`。セーブデータは `{score, playerX, playerY, playTime}` で位置と時間まで復帰可能。BGM (`data/bgm/title.wav`, `data/bgm/game.wav`) と SE (`data/se/select|confirm|cancel|fire|pause.wav`) は `tools/gen_audio_assets.py` で合成生成 (Python 標準ライブラリのみ、wave + math)。i18n 辞書は `data/i18n/demo11_{en,ja,zh-CN}.json`。実体は `data/demos/demo11_scene_showcase.js`。
- ブラウザ参照ページ: Demo 2 / 3 / 4 / 6 / 7 / 10 に `docs/demo{N}_reference.html` + `docs/demo{N}_verification.md` を用意（Demo 3 のみ `_text_verification.md`）。同じ描画コードをブラウザの Canvas 2D API（Demo 10 は同じ pixi.ui lib）で実行した「正解」と jsengine 側を見比べることで実装差分を切り分け可能。`python -m http.server 8000` 等で配信して `http://localhost:8000/docs/demo{N}_reference.html` を開く。
- `docs/demo10_text_compare.html` は pixi v7 `PIXI.TextMetrics` 風のスキャン (`#f00` 背景 + 黒テキスト → 上から非赤の行を探す) をブラウザ native Arial で実行して visible top / bottom を出す測定ツール。jsengine 側の同じ計測 (Canvas2D 経由) と比較してテキスト位置のフォント差を切り分けるのに使う。

### Standalone サンプル (samples/)

`-data samples/<name>` で起動する自己完結サンプル。標準 `data/` から独立しており、必要な lib / モデル / フォントを各フォルダに同梱する。

- `samples/vrm_starter/` — **VRM ベースシステム (vrmkit) + ひな型一式**。詳細は `samples/vrm_starter/README.md`。
  - `vrmkit/` (ESM ライブラリ): `core.js` (createRenderer / loadVRM / loadVRMA / renderFrame)、`actor.js` (VRMActor = VRMA 再生 + 表情 + 自動まばたき + 口パク + lookAt + procedural 歩行の排他制御)、`camera_rig.js` (OrbitFollowRig 三人称 / NovelCamera 望遠 fov20° の 2D 風構図プリセット closeUp/bustUp/waistUp/fullBody/twoShot)、`stage.js`、`overlay.js` (Canvas2D→GL 合成)、`novel_ui.js` (メッセージウィンドウ / タイプライタ / 選択肢)、`script_runner.js` (say/expr/motion/camera/choice/label/jump のコマンド配列インタプリタ)。
  - `scenes/`: explore_scene (WASD 移動 + VRMA エモート 1〜7 + NPC 会話)、novel_scene (ノベルスタイル、デモスクリプト入り)、dialogue_scene (任意シーンに pauseBelow で重ねる会話オーバーレイ)。Tab でモード切替。
  - **VRMA 対応**: `lib/three-vrm-animation.module.min.js` (@pixiv/three-vrm-animation v3.5.1、three-vrm と同版) を同梱。`loadVRM` が `VRMLookAtQuaternionProxy` を scene に追加してから `createVRMAnimationClip` する順序が必須。
  - ハマりどころ: (1) three-vrm の正規化リグは **バインド時の向き基準** (VRM0 = -Z 正面) なので、腕を下ろす等の定数ポーズ回転は `vrm.scene` ローカル系で腕方向を実測して符号を決める (`VRMActor._armSign`)。`rotateVRM0` は `vrm.scene.rotation.y = π` を入れるだけで正規化リグの軸は変わらない。(2) カメラフレーミングでボーンのワールド座標を読む前に `updateWorldMatrix(true, false)` が必要 (シーン配置直後はレンダ前で行列が古い)。(3) lib/ の ESM を main.js から直接 loadModule すると vrmkit 内の import と二重インスタンス化するので、必ず vrmkit 経由で使う。
  - REPL フック: `globalThis.__vrmstarter` に app / switchMode を公開。`-replfile` + `captureScreen` で両モードの自動検証が可能。
- `samples/anime25d/` — **Anime2.5DRig (852wa/Anime2.5DRig, MIT) の移植**。パーツ分け PSD を自動リギングして動かす 2.5D アバター (メッシュワープ + ステンシル瞳クリップ + 2重バネ髪物理)。詳細は `samples/anime25d/README.md`。
  - `lib/` は上流無改変 (ag-psd / rigger / genericparts)。`rig25d/` が組み込みライブラリ 3 分割: `loader.js` (データ作製部 `Rig25D` — PSD→rig + `.rig` バイナリキャッシュ)、`avatar.js` (表示機能部 `Avatar25D`)、`ui_panel.js` (テスト操作 UI `UIPanel25D`)。マイク口パク / カメラ追従 (MediaPipe) は機能カット、マウス追従は残置。
  - **buildRig は QuickJS だと 1280px PSD で約 1 分** (V8 なら数秒の処理)。`Rig25D.loadRig` が PSD サイズ + 先頭 64KB FNV ハッシュで照合する `.rig` キャッシュを PSD の隣に書き、2 回目以降は即起動。
  - ハマりどころ: (1) `new Canvas2D(w,h)` 自体が 2d コンテキストで `getContext("2d")` は無い。(2) ag-psd は readPsd 前に `agPsd.initializeCanvas()` で純 JS 実装 (`{width,height,data}` を返す createImageData) に差し替える (sysinit の canvas シム経由の auto-init に依存しない)。(3) rig パーツのテクスチャは `{width,height,data}` を `UNPACK_PREMULTIPLY_ALPHA_WEBGL=true` で texImage2D に渡す (straight のままだと premultiplied blend と不整合で白フチが出る)。
  - モデル PSD は権利上リポジトリ未同梱 (`psd/` を gitignore)。起動後に左上「画像を読み込む」ボタン → **`fs.showOpenFileDialog(filters)`** (このサンプル用に新設した SDL_ShowOpenFileDialog の Promise バインディング。コールバックは別スレッド→ `JsEngine::update` 冒頭の `file_dialog_drain` で resolve) で任意の場所の PSD を開く。キャッシュは選択 PSD の隣に書く。
  - **既知の制限**: リグ生成中 (約 1 分) は同期処理でイベントポンプが止まりウィンドウが応答なしになる。改善計画: buildRig のレイヤー単位チャンク実行 / Worker (別スレッド QuickJS) / Node での .rig 事前生成 (rigger.js は Node 互換)。
  - REPL フック: `globalThis.__anime25d` (isReady/state/avatar/panel/rigInfo/loadPsd)。
- `samples/gpu_hello/` — GPU 版の `gpu` API 一巡 (矩形・画像・回転・切り抜き・Canvas2D 文字・CPU 更新テクスチャ・drawMesh・まとめ描画)。 GLES 版で起動するとその旨を表示するだけ。
- `samples/pocket_hello/` — PocketJS の UI を `PocketUI` で動かす (`JSENGINE_USE_POCKET=ON`、 GLES 版・GPU 版とも。 GLES 版は T で ui.draw と ui.texture の表示を切り替え)。 UI ソースは `ui/` (TSX/Solid)、 `tools/build_pocket_ui.ps1 -PocketJs <checkout>` で `hello.pkb` を作る (bun 要、 `@pocketjs/framework` は checkout への junction)。 キー → `PocketUI.BUTTON_*`、 マウス → `setPointer` (論理座標 = 画面 / 2)、 UI からの `{"type":"press",...}` に `{"type":"state","value":{title}}` を返す。 REPL フック: `globalThis.__pocket` (ui / received / held / mode — held に `"BUTTON_DOWN"` 等を足すとキー押下の代わりになる、 mode は `"draw"` / `"texture"`)。 
- `samples/pocket_showcase/` — PocketJS の凝ったサンプル (タブ 4 枚: ホーム / 円弧ゲージとステータスバー / スライダー・3 択・スイッチの設定 / 図鑑とダイアログ、 トースト)。 `.pkb` は `data/pocket/showcase.pkb` を借りる (`tools/build_pocket_ui.ps1 -Ui samples/pocket_showcase/ui -Out data/pocket/showcase.pkb`)。 REPL フック `globalThis.__showcase` (app / log)。 タブは L/R (Q・E)、 設定の行は `FocusGrid columns={1}` + 行ごとの `ActionHandler` (← →、 `active={() => getFocused() === row}`)。
- `samples/pocket_adv/` — PocketJS の ADV (ノベルゲーム) 画面一式 (1280x720、 契約 `pocket/host_hd`)。 タイトル / 本編 (本文ウィンドウの字送り・オート・スキップ・クイックメニュー・選択肢、 ホイール上で履歴) / 履歴 (createScroller) / セーブ・ロード (6 枠 x 3 ページ、 上書き・ロードの確認) / 設定 (テキスト・サウンド・システム、 字送りの見本) / 確認ダイアログ / トースト。 UI (`ui/`、 state.ts に画面スタック・ホストとの取り決め・ヘルプ帯・確認ダイアログ、 画面ごとに .tsx) は表示と操作の通知だけで、 `main.js` が台本の進行・場面の背景 (Canvas2D、 UI は transparent で上に重なる)・セーブ枠と設定の localStorage を持つ。 `.pkb` は `samples/pocket_adv/adv.pkb`。 どの操作もパッド・キーボード・マウス・タッチでできる: `ui/nav.ts` (`setupFocusNav` = 画面上の位置で動く十字キー移動と押しっぱなし (`pushFocusController`、 `FocusGrid` は使わない)、 `setupHover`、 `setupTrack` = スライダーのドラッグ) と `parts.tsx` の設定の行。 REPL フック `globalThis.__adv` (app / game / settings / slots / log / screen)。 PocketJS のはまりどころ (不透明度 0 のノードにフォーカスできない、 部品の ref に三項演算子を渡すと呼ばれない、 画面全体のジェスチャーが既定のタップ押下より先に取る、 onScroll は onCleanup で外す) は docs/pocketjs_guide.md の 12 章。
