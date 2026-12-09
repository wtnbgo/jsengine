// ============================================================
// GPU 版の描画 (JSENGINE_RENDER=GPU のときだけビルドされる)
//
// SDL_GPU の共通ライブラリ kzgpu の上に、 JS 向けの 2D 描画 API `gpu` を載せる。
// WebGL (`gl`) の代わり。 語彙は吉里吉里Z の GpuCanvas など、 ほかの SDL_GPU 系エンジンの
// 2D API (drawTexture / fillRect / setMatrix / setClipRect / clear) にそろえている。
//
// 画面への出し方は吉里吉里Z の GPU 描画デバイスと同じ:
//   画面用のオフスクリーン (RGBA8) へ描く → SDL_CreateGPURenderer で作った
//   SDL_Renderer で SDL_RenderTexture → SDL_RenderPresent
// ============================================================
#pragma once
#ifdef JSENGINE_RENDER_GPU

#include <quickjs.h>
#include <SDL3/SDL.h>
#include <cstdint>
#include <string>
#include "kzgpu_host_api.h"

namespace TVPGpu { class Device; class Mesh2DRenderer; }

bool gpu2d_init(SDL_Window *window);          // デバイス・SDL_Renderer を作る
void gpu2d_uninit();
void gpu2d_bind(JSContext *ctx);              // global `gpu` を登録
void gpu2d_begin_frame();                     // 画面用オフスクリーンへのパスを開く (JS render() の前)
void gpu2d_end_frame();                       // パスを閉じて送り、 画面へ出す (JS render() の後)
bool gpu2d_capture(const std::string &path);  // 直近の画面を PNG に保存 (captureScreen)
void gpu2d_flush();                           // 積んである描画を送る (テクスチャを書き換える・手放す前)
const kzgpu_host_api *gpu2d_host_api();       // 外部描画部 (PocketJS など) へ渡す関数表。 未初期化なら nullptr

TVPGpu::Device *gpu2d_device();               // 未初期化なら nullptr
TVPGpu::Mesh2DRenderer *gpu2d_mesh();         // テクスチャの作成・更新に使う

#endif
