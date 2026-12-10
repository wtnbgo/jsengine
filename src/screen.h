// 画面の論理サイズとウィンドウへの出し方
//
// JS から見える画面の大きさ (論理サイズ。 既定 1280x720、 window.resizeTo で変わる) は
// ウィンドウの実サイズと切り離す。 ウィンドウマネージャがウィンドウを縮めたり最大化したり
// しても、 描画は論理サイズのまま行い、 縦横比を保って拡大縮小して出す (余白は黒)。
// マウス・タッチの座標は論理座標に戻して JS に渡す。
//
// GLES 版: ウィンドウの実サイズが論理サイズと違う間だけ、 論理サイズのオフスクリーン
//   (FBO) を「既定のフレームバッファ」として使い、 フレームの終わりに拡大縮小して画面へ写す。
//   同じ大きさなら今まで通り画面へ直接描く。 WebGL の bindFramebuffer(null) は
//   screen_default_fbo() に置き換わる。
// GPU 版: gpu2d の画面用オフスクリーンを論理サイズで作り、 出すときに screen_fit_rect に描く。
#pragma once

#include <SDL3/SDL.h>

// 論理サイズ
void screen_set_logical_size(int w, int h);
int screen_logical_width();
int screen_logical_height();

// ウィンドウの実ピクセルの中で、 論理画面を縦横比を保って置く矩形
SDL_FRect screen_fit_rect(SDL_Window *window);

// ウィンドウ座標 (SDL のマウス座標 = ウィンドウの点単位) → 論理座標
void screen_window_to_logical(SDL_Window *window, float wx, float wy, double *lx, double *ly);
// ウィンドウ座標での移動量 → 論理座標での移動量
double screen_window_scale_to_logical(SDL_Window *window);

#ifndef JSENGINE_RENDER_GPU
// GLES 版: フレームの始めに呼ぶ。 ウィンドウと論理サイズが違えばオフスクリーンを用意して bind する
void screen_gles_begin_frame(SDL_Window *window);
// GLES 版: フレームの終わり (SwapWindow の前) に呼ぶ。 オフスクリーンを画面へ拡大縮小して写す
void screen_gles_end_frame(SDL_Window *window);
// 今の「既定のフレームバッファ」(0 か オフスクリーン)
unsigned int screen_default_fbo();
#endif
