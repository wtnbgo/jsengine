// ============================================================
// jsengine デモの入口
// ============================================================
//
// 描画の系統 (ビルドで決まる globalThis.__RENDER__) でデモを選ぶ:
//   "gles" (OpenGL ES / WebGL 版) → main_gles.js (WebGL・Canvas2D・pixi.js・three.js・VRM・動画 ...)
//   "gpu"  (SDL_GPU 版)           → main_gpu.js  (gpu 2D API・Canvas2D・メッシュ・動画 ...)
// 画像・フォント・音・ライブラリ・PocketJS の UI (pocket/) は data/ の同じものを両方で使う。
//
// どちらのデモも Tab で PocketJS で作ったデモメニュー (pocket/demo_menu.pkb) を開く。

if (globalThis.__RENDER__ === "gpu") {
    loadModule("main_gpu.js");
} else {
    loadModule("main_gles.js");
}
