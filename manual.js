// ============================================================
// jsengine API リファレンス (入口)
// ============================================================
//
// jsengine には描画の系統が 2 つあり、 ビルド時にどちらか一方を選ぶ。 リファレンスは版ごとに分けてある
// (共通の API は両方に同じ内容を載せてあるので、 使う版の方だけ読めばよい):
//
//   manual_gles.js — GLES 版 (既定)。 OpenGL ES 3.0 で描き、 WebGL 2.0 互換の gl を持つ。
//                    pixi.js / three.js / VRM / RPG Maker MV もこちら。
//   manual_gpu.js  — GPU 版 (JSENGINE_RENDER=GPU)。 SDL_GPU (Vulkan / Direct3D 12 / Metal) で描き、
//                    gl の代わりに 2D 描画 API gpu を持つ。
//
// 共通: Canvas2D (ThorVG + glyphware の文字)、 Web Audio、 入力イベント、 Web Storage、 ファイル、
//       MoviePlayer、 REPL、 PocketJS の UI (PocketUI)。
// 動いている版は globalThis.__RENDER__ ("gles" / "gpu") で分かる。
// PocketJS での画面の作り方は docs/pocketjs_guide.md。
