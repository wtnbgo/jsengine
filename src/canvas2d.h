#pragma once
#include <quickjs.h>

// ThorVG 初期化/終了
void canvas2d_init();
void canvas2d_uninit();

// QuickJS に Canvas2D バインディングを登録
void canvas2d_bind(JSContext *ctx);

#ifdef JSENGINE_RENDER_GPU
#include <cstdint>
// GPU 版: obj が Canvas2D なら、 描画を反映した GPU テクスチャ (Mesh2D のハンドル、
// premultiplied の B,G,R,A) を返す。 Canvas2D でなければ nullptr
void *canvas2d_gpu_texture(JSContext *ctx, JSValueConst obj, uint32_t *w, uint32_t *h);
#endif
