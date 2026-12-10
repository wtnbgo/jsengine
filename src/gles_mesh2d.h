// OpenGL ES 3.0 で描く kzgpu の関数表 (GLES 版 + JSENGINE_USE_POCKET のときだけ)
//
// kzgpu_host_api のうち、 2D メッシュ用のテクスチャの作成・更新・解放と drawMesh2D だけを GLES で実装する。
// SDL_GPU のデバイスは無い (getDevice は NULL)。 kzpocket の GPU 版の描画部 (PocketGpu) はこの 4 つしか
// 使わないので、 GLES 版でも同じ描画部で PocketJS の UI を描ける。
//
// 描画先は「いま bind されているフレームバッファの、 いまのビューポート」。 座標は左上が原点 (y 下向き)。
// 描く前に GL の状態を保存し、 描き終わったら戻す (WebGL / pixi.js などの状態を壊さない)。
// 対応する描き方は α 合成 / 上書き / α 掛け済み / 加算と矩形クリップ。 ステンシル・色フィルタは無視する。
#pragma once

struct kzgpu_host_api;

const kzgpu_host_api *gles_mesh2d_host_api();   // GL コンテキストがある間だけ使う
void gles_mesh2d_uninit();                      // GL の資源を手放す (GL コンテキストを壊す前)
